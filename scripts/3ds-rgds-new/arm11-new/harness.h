#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "common/settings.h"
#include "core/arm/dynarmic/arm_tick_counts.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/process.h"
#ifdef ENABLE_GDBSTUB
#include "core/gdbstub/gdbstub.h"
#endif

#include "cpu.h"
#include "exclusive-bridge.h"
#include "fallback-profile.h"
#include "jit.h"
#include "legacy-budget.h"

namespace RgdsArm11Harness {

enum class Mode { Off, Baseline, Shadow, Hybrid, Mixed, Probe, Packet };

inline Mode SelectedMode() {
    static const Mode mode = [] {
        const char* env = std::getenv("PLUMOS_RGDS_ARM11_NEW");
        const std::string_view name = env ? env : "";
        if (name == "baseline") return Mode::Baseline;
        if (name == "shadow") return Mode::Shadow;
        if (name == "hybrid") return Mode::Hybrid;
        if (name == "mixed") return Mode::Mixed;
        if (name == "probe") return Mode::Probe;
        if (name == "packet") return Mode::Packet;
        return Mode::Off;
    }();
    return mode;
}

inline bool Active() {
    if (SelectedMode() == Mode::Off) return false;
#ifdef ENABLE_GDBSTUB
    if (GDBStub::IsConnected()) return false;
#endif
    return true;
}

constexpr unsigned instruction_limit = 16;
constexpr unsigned blocks_per_slice = 32;
constexpr unsigned legacy_steps_per_slice = 8;
constexpr unsigned packet_blocks_per_slice = 512;
constexpr unsigned cache_capacity = 256;
constexpr unsigned hot_cache_capacity = 2048;
constexpr unsigned hot_admission_count = 4;
constexpr unsigned shadow_stride = 127;

enum class Boundary {
    None, Code, Unsupported, Timing, Budget, Memory, Supervisor, State, Limit, NativeCheck,
    Cold, Count
};

struct Entry {
    u64 key{};
    std::array<u32, instruction_limit> instructions{};
    std::optional<RgdsArm11::NativeBlock> native;
    u64 ticks{};
    Boundary rejected{};
    bool valid{};
};

struct Candidate {
    const Entry* entry{};
    Boundary boundary{};
    u32 instruction{};
};

struct WarmSlot {
    u64 key{};
    u32 first{};
    unsigned visits{};
};

struct Stats {
    std::array<Entry, hot_cache_capacity> cache;
    std::array<WarmSlot, hot_cache_capacity> warm;
    std::chrono::steady_clock::time_point last_report{};
    u64 runs{};
    u64 native_blocks{};
    u64 native_instructions{};
    u64 native_ticks{};
    u64 native_literal_blocks{};
    u64 native_entry_blocks{};
    u64 native_entry_ldm_blocks{};
    u64 native_direct_read_blocks{};
    u64 native_direct_read_rejected{};
    u64 native_direct_read_rejected_no_page{};
    u64 native_direct_read_alternate_prepared{};
    u64 native_vfp_blocks{};
    u64 native_tls_blocks{};
    u64 native_stack_blocks{};
    u64 native_stack_words{};
    u64 native_stack_rejected{};
    u64 entry_admitted{};
    u64 entry_refused{};
    u64 interpreted_instructions{};
    u64 interpreted_ticks{};
    u64 interpreted_stores{};
    u64 store_refused{};
    u64 interpreted_tls{};
    u64 interpreted_vfp{};
    u64 interpreted_pushes{};
    u64 buffered_store_words{};
    u64 interpreted_exclusive_loads{};
    u64 interpreted_exclusive_stores{};
    u64 interpreted_exclusive_lost{};
    u64 compiled_blocks{};
    u64 cached_blocks{};
    u64 hot_admissions{};
    u64 native_evictions{};
    u64 shadow_probes{};
    u64 shadow_checked{};
    u64 shadow_ticks{};
    u64 shadow_mismatches{};
    u64 shadow_tick_mismatches{};
    u64 native_check_samples{};
    u64 native_check_unavailable{};
    u64 native_check_mismatches{};
    u64 legacy_dispatches{};
    u64 legacy_ticks{};
    u64 legacy_steps{};
    u64 legacy_step_ticks{};
    u64 legacy_step_halts{};
    u64 legacy_packets{};
    u64 legacy_packet_ticks{};
    u64 legacy_packet_halts{};
    u64 legacy_packet_overrun_ticks{};
    u64 native_pc_load_blocks{};
    Boundary terminal_boundary{};
    FallbackProfile fallback_profile;
    bool disabled_after_mismatch{};
    std::array<u64, static_cast<unsigned>(Boundary::Count)> boundaries{};
    std::array<u64, 8> unsupported_arm{};
    std::array<u64, 8> unsupported_thumb{};
    std::array<u64, 5> unsupported_immediate_transfer{};
    u64 unsupported_block_load{};
    u64 unsupported_block_store{};
};

inline void Stop(Stats& stats, Boundary boundary, bool thumb, u32 instruction = 0) {
    ++stats.boundaries[static_cast<unsigned>(boundary)];
    if (boundary == Boundary::Unsupported) {
        if (thumb) ++stats.unsupported_thumb[(instruction >> 13) & 7];
        else {
            const unsigned group = (instruction >> 25) & 7;
            ++stats.unsupported_arm[group];
            if (group == 2) {
                const bool load = instruction & (1u << 20);
                const bool plain = (instruction & 0x01200000) == 0x01000000;
                const unsigned base = (instruction >> 16) & 15;
                const unsigned dest = (instruction >> 12) & 15;
                const unsigned kind = !load ? 0 : !plain ? 1 : dest == 15 ? 2 : base == 15 ? 3 : 4;
                ++stats.unsupported_immediate_transfer[kind];
            } else if (group == 4) {
                if (instruction & (1u << 20)) ++stats.unsupported_block_load;
                else ++stats.unsupported_block_store;
            }
        }
    }
}

// Shadow reads neither trigger I/O nor flush GPU-cached pages. Speculative writes are denied.
inline bool ReadRam(void* context, u32 address, unsigned bytes, u32& value) {
    if (bytes != 1 && bytes != 2 && bytes != 4) return false;
    if ((address & (bytes - 1)) != 0) return false;
    auto& pages = *static_cast<Memory::PageTable*>(context);
    const auto page = address >> Memory::CITRA_PAGE_BITS;
    const auto* pointer = pages.GetPointerArray()[page];
    if (!pointer || pages.attributes[page] != Memory::PageType::Memory) return false;
    pointer += address & Memory::CITRA_PAGE_MASK;
    value = 0;
    for (unsigned i = 0; i < bytes; ++i) value |= static_cast<u32>(pointer[i]) << (i * 8);
    return true;
}

inline bool DeclineWrite(void*, u32, unsigned, u32) { return false; }

inline bool Enabled(const char* name) {
    const char* env = std::getenv(name);
    return env && std::string_view{env} == "1";
}

inline bool LiteralEnabled() {
    static const bool enabled = Enabled("PLUMOS_RGDS_ARM11_NEW_PC_LITERAL");
    return enabled;
}

inline bool EntryReadEnabled() {
    static const bool enabled = Enabled("PLUMOS_RGDS_ARM11_NEW_ENTRY_LDR");
    return enabled;
}

inline bool NativeCodegenEnabled() {
    static const bool enabled = Enabled("PLUMOS_RGDS_ARM11_NATIVE_CODEGEN");
    return enabled;
}

inline bool NativeStackStoresEnabled() {
    static const bool enabled = Enabled("PLUMOS_RGDS_ARM11_NATIVE_STACK_STORES");
    return enabled;
}

inline bool NativeAlternatePageEnabled() {
    static const bool enabled = Enabled("PLUMOS_RGDS_ARM11_NATIVE_ALT_PAGE");
    return enabled;
}

inline bool StoreEnabled() {
    static const bool enabled = Enabled("PLUMOS_RGDS_ARM11_NEW_STORE");
    return enabled;
}

inline bool MeasuredOpsEnabled() {
    static const bool enabled = Enabled("PLUMOS_RGDS_ARM11_NEW_MEASURED_OPS");
    return enabled;
}

inline bool HotAdmissionEnabled() {
    static const bool enabled = Enabled("PLUMOS_RGDS_ARM11_NEW_HOT");
    return enabled;
}

inline unsigned HotThreshold() {
    static const unsigned threshold = [] {
        const char* env = std::getenv("PLUMOS_RGDS_ARM11_NEW_HOT_THRESHOLD");
        if (!env) return hot_admission_count;
        const std::string_view name{env};
        unsigned value{};
        const auto result = std::from_chars(name.data(), name.data() + name.size(), value);
        if (result.ec == std::errc{} && result.ptr == name.end() &&
            value >= hot_admission_count && value <= 256) return value;
        return hot_admission_count;
    }();
    return threshold;
}

struct LiteralPage {
    Memory::PageTable& pages;
    u32 base;
};

inline bool ReadLiteral(void* context, u32 address, unsigned bytes, u32& value) {
    auto& page = *static_cast<LiteralPage*>(context);
    return bytes == 4 && (address & ~Memory::CITRA_PAGE_MASK) == page.base &&
           ReadRam(&page.pages, address, bytes, value);
}

struct EntryRam {
    Stats& stats;
    const Kernel::Process& process;
    Memory::PageTable& pages;
    std::uintptr_t first_fcram;
    std::uintptr_t limit_fcram;
};

struct FcramAccess {
    const Kernel::VirtualMemoryArea& mapping;
    std::uintptr_t address;
};

inline std::optional<FcramAccess> NormalFcram(const EntryRam& entry, u32 address, unsigned bytes,
                                              bool store) {
    if ((bytes != 1 && bytes != 4) || (address & (bytes - 1)) != 0) return {};
    const auto& manager = entry.process.vm_manager;
    const auto vma = manager.FindVMA(address);
    if (vma == manager.vma_map.end()) return {};
    const auto& mapping = vma->second;
    const auto kind = mapping.meminfo_state;
    const auto length = mapping.backing_memory.GetSize();
    const auto delta = address - mapping.base;
    if (mapping.type != Kernel::VMAType::BackingMemory || length < bytes || delta > length - bytes ||
        static_cast<u64>(delta) + bytes > mapping.size) return {};
    if (store) {
        if (mapping.permissions != Kernel::VMAPermission::ReadWrite ||
            (kind != Kernel::MemoryState::Private && kind != Kernel::MemoryState::Locked)) return {};
    } else if (!(static_cast<unsigned>(mapping.permissions) &
                 static_cast<unsigned>(Kernel::VMAPermission::Read)) ||
        (kind != Kernel::MemoryState::Code && kind != Kernel::MemoryState::Private &&
         kind != Kernel::MemoryState::Locked)) {
        return {};
    }

    const auto page = address >> Memory::CITRA_PAGE_BITS;
    const auto* backing = entry.pages.GetPointerArray()[page];
    if (!backing || entry.pages.attributes[page] != Memory::PageType::Memory) return {};
    const auto host = reinterpret_cast<std::uintptr_t>(backing) + (address & Memory::CITRA_PAGE_MASK);
    if (entry.limit_fcram < bytes || host < entry.first_fcram || host > entry.limit_fcram - bytes ||
        host != reinterpret_cast<std::uintptr_t>(mapping.backing_memory.GetPtr() + delta)) {
        return {};
    }
    return FcramAccess{mapping, host};
}

inline bool ReadEntryRam(void* context, u32 address, unsigned bytes, u32& value) {
    auto& entry = *static_cast<EntryRam*>(context);
    if (!NormalFcram(entry, address, bytes, false) || !ReadRam(&entry.pages, address, bytes, value)) {
        ++entry.stats.entry_refused;
        return false;
    }
    ++entry.stats.entry_admitted;
    return true;
}

inline RgdsArm11::DirectReadPage PrepareDirectReadPage(const EntryRam& ram, u32 prediction) {
    static_assert(Memory::CITRA_PAGE_SIZE == 4096);
    const u32 base = prediction & ~Memory::CITRA_PAGE_MASK;
    const auto access = NormalFcram(ram, base, 4, false);
    if (!access) return {};
    const auto end = static_cast<u64>(base) + Memory::CITRA_PAGE_SIZE;
    const auto& mapping = access->mapping;
    const auto delta = end - mapping.base;
    if (delta > mapping.size || delta > mapping.backing_memory.GetSize() ||
        ram.limit_fcram - access->address < Memory::CITRA_PAGE_SIZE) return {};
    return {reinterpret_cast<const std::byte*>(access->address), base};
}

struct PendingStore {
    u32 address;
    unsigned bytes;
    u32 value;
};

struct BufferedTransfer {
    BufferedTransfer(const EntryRam& ram, unsigned max_stores, bool ordered_words)
        : ram(ram), max_stores(max_stores), ordered_words(ordered_words) {}

    const EntryRam& ram;
    std::array<PendingStore, 32> stores;
    unsigned count{};
    unsigned max_stores{};
    bool ordered_words{};
};

inline bool QueueStore(void* context, u32 address, unsigned bytes, u32 value) {
    auto& transfer = *static_cast<BufferedTransfer*>(context);
    if (transfer.count == transfer.max_stores || (bytes != 1 && bytes != 4)) return false;
    if (transfer.count != 0) {
        const auto& previous = transfer.stores[transfer.count - 1];
        if (bytes != previous.bytes || address != static_cast<u64>(previous.address) + bytes) return false;
    }
    transfer.stores[transfer.count++] = {address, bytes, value};
    return true;
}

inline bool ReadBuffered(void* context, u32 address, unsigned bytes, u32& value) {
    const auto& transfer = *static_cast<BufferedTransfer*>(context);
    if (bytes != sizeof(value)) return false;
    const auto access = NormalFcram(transfer.ram, address, bytes, false);
    if (!access) return false;
    // Preserve the aligned word access and acquire ordering of Dynarmic VFP.
    std::memcpy(&value, reinterpret_cast<const void*>(access->address), sizeof(value));
    std::atomic_thread_fence(std::memory_order_acquire);
    return true;
}

inline bool AllowExclusiveWord(void* context, u32 address, bool write) {
    return NormalFcram(*static_cast<EntryRam*>(context), address, 4, write).has_value();
}

inline bool AppliesToSingleStore(u32 word) {
    // STR / STRB immediate, pre-indexed with no base writeback. No PC operands.
    return (word >> 28) < 15 && (word & 0x0f300000) == 0x05000000 &&
           ((word >> 16) & 15) != 15 && ((word >> 12) & 15) != 15;
}

inline bool AppliesToStackPush(u32 word) {
    constexpr u32 unpredictable = (1u << 13) | (1u << 15);
    return (word >> 28) < 15 && (word & 0x0fff0000) == 0x092d0000 &&
           !(word & unpredictable) && (word & 0xffff);
}

inline bool CommitStores(const BufferedTransfer& transfer, Core::System& system) {
    const auto& ram = transfer.ram;
    const auto& first = transfer.stores.front();
    const auto& last = transfer.stores[transfer.count - 1];
    const auto access = NormalFcram(ram, first.address, first.bytes, true);
    if (!access) return false;
    if (transfer.count > 1) {
        const auto tail = NormalFcram(ram, last.address, last.bytes, true);
        if (!tail || &access->mapping != &tail->mapping ||
            ((first.address ^ last.address) & ~Memory::CITRA_PAGE_MASK) != 0) return false;
    }
    const auto length = static_cast<u64>(last.address) + last.bytes - first.address;
    // Protect against a writable alias into code, GPU/DSP sharing, or any other
    // mapped view of the same bytes. Inspect the current maps before the write.
    for (const auto& process : system.Kernel().GetProcessList()) {
        for (const auto& region : process->vm_manager.vma_map) {
            const auto& mapping = region.second;
            if (&mapping == &access->mapping || mapping.type != Kernel::VMAType::BackingMemory ||
                !mapping.backing_memory) continue;
            const auto other = reinterpret_cast<std::uintptr_t>(mapping.backing_memory.GetPtr());
            const auto bytes = std::min<std::size_t>(mapping.size, mapping.backing_memory.GetSize());
            if (other <= access->address ? access->address - other < bytes
                                         : other - access->address < length) return false;
        }
    }

    // Validate the complete contiguous range before the first store. For
    // transfers with multiple ARM words, preserve the ordered store sequence.
    if (transfer.count > 1) std::atomic_thread_fence(std::memory_order_seq_cst);
    auto& memory = system.Memory();
    for (const auto& store : std::span{transfer.stores}.first(transfer.count)) {
        if (transfer.ordered_words) std::atomic_thread_fence(std::memory_order_release);
        if (store.bytes == 1) memory.Write8(ram.process, store.address, static_cast<u8>(store.value));
        else memory.Write32(ram.process, store.address, store.value);
    }
    if (transfer.count > 1) std::atomic_thread_fence(std::memory_order_seq_cst);
    return true;
}

inline bool CommitNativeStack(const RgdsArm11::NativeStoreBatch& batch, const EntryRam& ram,
                              Core::System& system) {
    if (!batch.count) return true;
    if (batch.count > batch.values.size() ||
        static_cast<u64>(batch.base) + 4 * batch.count > (u64{1} << 32)) return false;
    BufferedTransfer transfer{ram, batch.count, false};
    for (unsigned i = 0; i < batch.count; ++i) {
        if (!QueueStore(&transfer, batch.base + 4 * i, 4, batch.values[i])) return false;
    }
    return CommitStores(transfer, system);
}

inline bool UserLittleEndian(u32 cpsr) { return (cpsr & 0x0700fe1f) == 0x10; }

inline bool ArmConditionPassed(u32 condition, u32 cpsr) {
    const bool n = cpsr & (1u << 31);
    const bool z = cpsr & (1u << 30);
    const bool c = cpsr & (1u << 29);
    const bool v = cpsr & (1u << 28);
    const bool passed[] = {z, c, n, v, c && !z, n == v, !z && n == v, true};
    return condition >= 14 || (passed[condition / 2] != static_cast<bool>(condition & 1));
}

inline RgdsArm11::State Capture(const Dynarmic::A32::Jit& legacy) {
    RgdsArm11::State state;
    std::ranges::copy(legacy.Regs(), state.r);
    state.cpsr = legacy.Cpsr();
    return state;
}

inline void Commit(Dynarmic::A32::Jit& legacy, const RgdsArm11::State& state) {
    std::ranges::copy(state.r, legacy.Regs().begin());
    legacy.SetCpsr(state.cpsr);
}

inline std::size_t CodeLimit(const Kernel::Process& process, u32 address, unsigned width) {
    const auto& manager = process.vm_manager;
    const auto vma = manager.FindVMA(address);
    if (vma == manager.vma_map.end() ||
        vma->second.permissions != Kernel::VMAPermission::ReadExecute ||
        (address & (width - 1)) != 0) return 0;
    const auto& mapping = vma->second;
    const auto remaining_page = Memory::CITRA_PAGE_SIZE - (address & Memory::CITRA_PAGE_MASK);
    const auto remaining_mapping = static_cast<u64>(mapping.base) + mapping.size - address;
    return std::min<u64>({remaining_page / width, remaining_mapping / width, instruction_limit});
}

inline bool LiteralPermitted(const Kernel::Process& process, u32 pc) {
    if (!LiteralEnabled()) return false;
    const u32 base = pc & ~Memory::CITRA_PAGE_MASK;
    const auto& manager = process.vm_manager;
    const auto vma = manager.FindVMA(base);
    if (vma == manager.vma_map.end()) return false;
    const auto& mapping = vma->second;
    return mapping.permissions == Kernel::VMAPermission::ReadExecute &&
           mapping.meminfo_state == Kernel::MemoryState::Code &&
           static_cast<u64>(base) + Memory::CITRA_PAGE_SIZE <=
               static_cast<u64>(mapping.base) + mapping.size;
}

inline Candidate GetBlock(Stats& stats, const Kernel::Process& process, Memory::PageTable& pages,
                          u32 address, bool thumb) {
    const unsigned width = thumb ? 2 : 4;
    const std::size_t count = CodeLimit(process, address, width);
    u32 first{};
    if (!count || !ReadRam(&pages, address, width, first)) return {nullptr, Boundary::Code};

    const bool literal = LiteralPermitted(process, address);
    const bool entry_read = EntryReadEnabled();
    const bool extended = NativeCodegenEnabled();
    const bool native_stack = NativeStackStoresEnabled();
    const bool alternate_page = NativeAlternatePageEnabled();
    const bool hot = HotAdmissionEnabled();
    const u64 key = (static_cast<u64>(address) << 3) | (unsigned{entry_read} << 2) |
                    (unsigned{literal} << 1) | unsigned{thumb};
    const unsigned capacity = hot ? hot_cache_capacity : cache_capacity;
    const auto slot = ((address / width) ^ (address >> 12) ^ unsigned{thumb}) % capacity;
    Entry& entry = stats.cache[slot];
    if (entry.valid && entry.key == key && entry.instructions[0] == first) {
        if (!entry.native) return {nullptr, entry.rejected, first};
        const std::size_t words = entry.native->InstructionCount();
        if (words > count) return {nullptr, Boundary::Code};
        const auto* const source = pages.GetPointerArray()[address >> Memory::CITRA_PAGE_BITS] +
                                   (address & Memory::CITRA_PAGE_MASK);
        bool matches = true;
        if (!thumb) {
            matches = std::memcmp(source, entry.instructions.data(), words * width) == 0;
        } else {
            for (std::size_t i = 1; i < words; ++i) {
                u16 word{};
                std::memcpy(&word, source + i * width, width);
                if (word == entry.instructions[i]) continue;
                matches = false;
                break;
            }
        }
        if (matches) {
            ++stats.cached_blocks;
            return {&entry, Boundary::None, first};
        }
    }

    if (hot) {
        const unsigned threshold = HotThreshold();
        WarmSlot& warm = stats.warm[slot];
        if (!warm.visits || warm.key != key || warm.first != first) warm = {key, first, 1};
        else if (warm.visits < threshold) ++warm.visits;
        if (warm.visits < threshold) return {nullptr, Boundary::Cold, first};
        ++stats.hot_admissions;
    }

    std::array<u32, instruction_limit> instructions{};
    instructions[0] = first;
    for (std::size_t i = 1; i < count; ++i) {
        if (!ReadRam(&pages, address + static_cast<u32>(i) * width, width, instructions[i])) {
            return {nullptr, Boundary::Code};
        }
    }

    auto native = RgdsArm11::NativeBlock::Compile(std::span{instructions}.first(count), thumb, literal,
                                                entry_read, extended, extended, native_stack, alternate_page);
    stats.native_evictions += entry.native.has_value();
    if (!native || native->InstructionCount() == 0 || native->InstructionCount() > count) {
        entry = {key, instructions, std::nullopt, 0, Boundary::Unsupported, true};
        return {nullptr, Boundary::Unsupported, first};
    }

    const std::size_t compiled = native->InstructionCount();
    u64 ticks = 0;
    std::size_t safe = 0;
    for (; safe < compiled; ++safe) {
        const u32 word = instructions[safe];
        const auto cost = Core::TicksForInstruction(thumb, word);
        // This harness models a failed ARM condition as one tick. A native
        // block reports no per-instruction condition result to its caller.
        if (!thumb && (word >> 28) < 14 && cost != 1) break;
        ticks += cost;
    }
    if (safe != compiled) {
        if (safe != 0) {
            native = RgdsArm11::NativeBlock::Compile(std::span{instructions}.first(safe), thumb, literal,
                                                    entry_read, extended, extended, native_stack, alternate_page);
        }
        if (safe == 0 || !native || native->InstructionCount() != safe) {
            entry = {key, instructions, std::nullopt, 0, Boundary::Timing, true};
            return {nullptr, Boundary::Timing, first};
        }
    }
    entry = {key, instructions, std::move(native), ticks, Boundary::None, true};
    ++stats.compiled_blocks;
    return {&entry, Boundary::None, first};
}

inline Candidate Interpret(Stats& stats, Core::ARM_Interface& cpu, Dynarmic::A32::Jit& legacy,
                           Core::Timing::Timer& timer, Core::System& system, EntryRam& ram,
                           RgdsArm11::State& state) {
    const auto address = state.r[15];
    const bool thumb = (state.cpsr & 0x20) != 0;
    const unsigned width = thumb ? 2 : 4;
    u32 instruction{};
    if (!CodeLimit(ram.process, address, width) || !ReadRam(&ram.pages, address, width, instruction)) {
        return {nullptr, Boundary::Code};
    }
    if (thumb && instruction >= 0xe800) return {nullptr, Boundary::Unsupported, instruction};

    const u64 ticks = !thumb && !ArmConditionPassed(instruction >> 28, state.cpsr)
                          ? 1 : Core::TicksForInstruction(thumb, instruction);
    if (timer.GetDowncount() < static_cast<s64>(ticks)) return {nullptr, Boundary::Budget, instruction};
    const bool execute = thumb || ArmConditionPassed(instruction >> 28, state.cpsr);
    const bool measured = !thumb && MeasuredOpsEnabled();
    const bool tls = measured && (instruction & 0x0fff0fff) == 0x0e1d0f70;
    const bool vmrs = measured && (instruction & 0x0fff0fff) == 0x0ef10a10;
    const bool vfp_transfer = measured && (instruction & 0x0e000e00) == 0x0c000a00;
    const bool push = measured && AppliesToStackPush(instruction);
    const bool exclusive = !thumb && RgdsArm11ExclusiveBridge::Enabled() &&
                           RgdsArm11ExclusiveBridge::IsWord(instruction);
    const bool single_store = StoreEnabled() && !thumb && AppliesToSingleStore(instruction);
    BufferedTransfer transfer{ram, vfp_transfer ? 32u : push ? 16u : 1u, vfp_transfer};
    const RgdsArm11::Memory checked{&transfer, ReadBuffered, QueueStore};
    const RgdsArm11::Memory ordinary{&ram.pages, ReadRam, DeclineWrite};
    auto next = state;
    RgdsArm11::StepResult result;
    if (exclusive) {
        const auto outcome = RgdsArm11ExclusiveBridge::StepWord(
            next, legacy, instruction, &ram, AllowExclusiveWord);
        using Effect = RgdsArm11ExclusiveBridge::Effect;
        stats.interpreted_exclusive_loads += outcome.effect == Effect::Load;
        stats.interpreted_exclusive_stores += outcome.effect == Effect::Stored;
        stats.interpreted_exclusive_lost += outcome.effect == Effect::Lost;
        result = outcome.result;
    } else if (tls) {
        result = RgdsArm11::StepThreadPointer(next, instruction,
                                             execute ? cpu.GetCP15Register(CP15_THREAD_URO) : 0);
    } else if (vmrs || vfp_transfer) {
        // Azahar's HLE guest can use VFP even with a zero saved FPEXC.
        // Match that access in the scratch state without changing guest FPEXC.
        next.fpexc = 1u << 30;
        next.fpscr = legacy.Fpscr();
        if (vfp_transfer && execute) std::copy_n(legacy.ExtRegs().begin(), 32, next.s);
        result = RgdsArm11::StepVfp(next, checked, instruction);
    } else if (thumb) {
        result = RgdsArm11::StepThumb(next, ordinary, static_cast<u16>(instruction));
    } else {
        result = RgdsArm11::StepArm(next, (push || single_store) ? checked : ordinary, instruction);
    }
    if (result == RgdsArm11::StepResult::Unsupported) return {nullptr, Boundary::Unsupported, instruction};
    if (result == RgdsArm11::StepResult::Supervisor) return {nullptr, Boundary::Supervisor, instruction};
    if (result == RgdsArm11::StepResult::MemoryFault) return {nullptr, Boundary::Memory, instruction};
    if (!UserLittleEndian(next.cpsr)) return {nullptr, Boundary::State, instruction};
    if ((push || single_store) && execute != (transfer.count != 0)) {
        return {nullptr, Boundary::State, instruction};
    }
    if (transfer.count != 0) {
        if (!CommitStores(transfer, system)) {
            ++stats.store_refused;
            return {nullptr, Boundary::Memory, instruction};
        }
        ++stats.interpreted_stores;
        stats.buffered_store_words += transfer.count;
    }

    if (vfp_transfer && execute) std::ranges::copy(next.s, legacy.ExtRegs().begin());
    stats.interpreted_tls += tls && execute;
    stats.interpreted_vfp += (vmrs || vfp_transfer) && execute;
    stats.interpreted_pushes += push && execute;

    state = next;
    timer.AddTicks(ticks);
    ++stats.interpreted_instructions;
    stats.interpreted_ticks += ticks;
    return {};
}

struct NativeReferenceMemory {
    Memory::PageTable& pages;
    RgdsArm11::NativeStoreBatch staged{};

    static bool Read(void* context, u32 address, unsigned width, u32& value) {
        return ReadRam(&static_cast<NativeReferenceMemory*>(context)->pages, address, width, value);
    }

    static bool Record(void* context, u32 address, unsigned width, u32 value) {
        auto& write = static_cast<NativeReferenceMemory*>(context)->staged;
        if (width != 4 || write.count == write.values.size() ||
            (write.count && static_cast<u64>(write.base) + 4 * write.count != address)) return false;
        if (!write.count) write.base = address;
        write.values[write.count++] = value;
        return true;
    }
};

inline bool CheckNative(Stats& stats, const Entry& entry, Memory::PageTable& pages,
                        const RgdsArm11::State& before, const RgdsArm11::State& actual,
                        const RgdsArm11::NativeStoreBatch& stores) {
    auto expected = before;
    const bool thumb = (before.cpsr & 0x20) != 0;
    const unsigned width = thumb ? 2 : 4;
    NativeReferenceMemory reference{pages};
    const RgdsArm11::Memory memory{&reference, NativeReferenceMemory::Read,
                                 entry.native->UsesStackStore() ? NativeReferenceMemory::Record : DeclineWrite};
    for (std::size_t i = 0; i < entry.native->InstructionCount(); ++i) {
        if (expected.r[15] != before.r[15] + static_cast<u32>(i) * width ||
            ((expected.cpsr ^ before.cpsr) & 0x20) != 0) {
            ++stats.native_check_unavailable;
            return true;
        }
        const u32 word = entry.instructions[i];
        auto result = thumb ? RgdsArm11::StepThumb(expected, memory, static_cast<u16>(word))
                            : RgdsArm11::StepArm(expected, memory, word);
        if (!thumb && entry.native->UsesThreadPointer() && result == RgdsArm11::StepResult::Unsupported) {
            result = RgdsArm11::StepThreadPointer(expected, word, expected.thread_pointer);
        }
        if (!thumb && entry.native->UsesVfp() && result == RgdsArm11::StepResult::Unsupported) {
            result = RgdsArm11::StepVfp(expected, memory, word);
        }
        if (result != RgdsArm11::StepResult::Executed) {
            ++stats.native_check_unavailable;
            return true;
        }
    }

    ++stats.native_check_samples;
    const auto& pending = reference.staged;
    const bool same_stores = pending.count == stores.count && (!pending.count ||
        (pending.base == stores.base && std::ranges::equal(std::span{pending.values}.first(pending.count),
                                                          std::span{stores.values}.first(stores.count))));
    if (same_stores && std::ranges::equal(expected.r, actual.r) && expected.cpsr == actual.cpsr &&
        (!entry.native->UsesVfp() || (expected.fpscr == actual.fpscr &&
                                    std::ranges::equal(expected.s, actual.s)))) return true;

    ++stats.native_check_mismatches;
    stats.disabled_after_mismatch = true;
    std::fprintf(stderr,
                 "RGDS ARM11 NATIVE MISMATCH pc=%08x instruction=%08x count=%zu thumb=%u "
                 "next_pc=%08x/%08x flags=%08x/%08x\n",
                 before.r[15], entry.instructions[0], entry.native->InstructionCount(),
                 unsigned{thumb}, expected.r[15], actual.r[15], expected.cpsr, actual.cpsr);
    return false;
}

// A missing result means the normal Run must handle the boundary. False means
// the reference CPU requested a halt, so the caller must exit the scheduler slice.
inline std::optional<bool> LegacyStep(Stats& stats, Core::Timing::Timer& timer,
                                      Dynarmic::A32::Jit& legacy, const Kernel::Process& process,
                                      Memory::PageTable& pages, const RgdsArm11::State& current,
                                      Boundary boundary) {
    const u32 address = current.r[15];
    const bool thumb = (current.cpsr & 0x20) != 0;
    const unsigned width = thumb ? 2 : 4;
    const auto count = CodeLimit(process, address, width);
    u32 word{};
    if (!count || !ReadRam(&pages, address, width, word)) return {};
    if (thumb) {
        // Leave SVC and traps in the reference dispatcher. On this ARM11,
        // only the Thumb BL/BLX pair enters the reference as a wide step.
        if ((word & 0xff00) == 0xbe00 || (word & 0xfe00) == 0xde00) return {};
        if (word >= 0xe800) {
            u32 suffix{};
            if ((word & 0xf800) != 0xf000 || count < 2 ||
                !ReadRam(&pages, address + 2, 2, suffix) ||
                ((suffix & 0xf800) != 0xf800 && (suffix & 0xf801) != 0xe800)) return {};
            word = (word << 16) | suffix;
        }
    } else if ((word & 0x0f000000) == 0x0f000000 ||
               (word & 0x0ff000f0) == 0x01200070 || (word & 0x0ff000f0) == 0x07f000f0) {
        return {};
    }
    const u64 ticks = !thumb && !ArmConditionPassed(word >> 28, current.cpsr)
                          ? 1 : Core::TicksForInstruction(thumb, word);
    if (timer.GetDowncount() < static_cast<s64>(ticks)) return {};

    Commit(legacy, current);
    const auto start = timer.GetTicks();
    const auto reason = legacy.Step();
    const auto elapsed = timer.GetTicks() - start;
    ++stats.legacy_steps;
    stats.legacy_step_ticks += elapsed;
    stats.legacy_ticks += elapsed;
    if (stats.fallback_profile.Active()) {
        stats.fallback_profile.Add(FallbackProfile::Path::Step, unsigned(boundary), thumb, word, elapsed);
    }
    if (reason == Dynarmic::HaltReason::Step) return true;
    ++stats.legacy_step_halts;
    return false;
}

inline bool RunNewPrefix(Stats& stats, Core::ARM_Interface& cpu, Core::Timing::Timer& timer,
                         Dynarmic::A32::Jit& legacy,
                         Core::System& system, const Kernel::Process& process,
                         Memory::PageTable& pages, Mode mode) {
    auto state = Capture(legacy);
    EntryRam entry_ram{stats, process, pages, 0, 0};
    const bool packets = mode == Mode::Packet && RgdsArm11LegacyBudget::Cycles() != 0;
    if (NativeCodegenEnabled() || NativeStackStoresEnabled() || EntryReadEnabled() ||
        (mode != Mode::Hybrid && (StoreEnabled() || MeasuredOpsEnabled() ||
                                                      RgdsArm11ExclusiveBridge::Enabled()))) {
        auto& memory = system.Memory();
        entry_ram.first_fcram = reinterpret_cast<std::uintptr_t>(memory.GetFCRAMPointer(0));
        entry_ram.limit_fcram = reinterpret_cast<std::uintptr_t>(
            memory.GetFCRAMPointer(Memory::FCRAM_N3DS_SIZE));
    }
    bool dirty = false;
    unsigned legacy_steps = 0;
    RgdsArm11::NativeStoreBatch staged{};
    Boundary stop = Boundary::Limit;
    bool thumb = (state.cpsr & 0x20) != 0;
    u32 instruction = 0;
    const unsigned block_limit = packets ? packet_blocks_per_slice : blocks_per_slice;
    for (unsigned block = 0; block < block_limit; ++block) {
        const auto remaining = timer.GetDowncount();
        if (remaining <= 0) {
            stop = Boundary::Budget;
            break;
        }
        thumb = (state.cpsr & 0x20) != 0;
        const auto candidate = GetBlock(stats, process, pages, state.r[15], thumb);
        const auto* entry = candidate.entry;
        if (entry && entry->native->UsesThreadPointer()) {
            state.thread_pointer = cpu.GetCP15Register(CP15_THREAD_URO);
        }
        if (entry && entry->native->UsesVfp()) {
            // Azahar HLE leaves FPEXC zero while granting VFP user access.
            state.fpexc = 1u << 30;
            state.fpscr = legacy.Fpscr();
            std::copy_n(legacy.ExtRegs().begin(), 32, state.s);
        }
        const auto start = state;
        staged.count = 0;
        bool ran = false;
        if (entry && entry->ticks != 0 && entry->ticks <= static_cast<u64>(remaining)) {
            if (entry->native->UsesLiteralReads() || entry->native->UsesEntryRead() ||
                entry->native->UsesDirectRead() || entry->native->UsesStackStore()) {
                LiteralPage page{pages, state.r[15] & ~Memory::CITRA_PAGE_MASK};
                auto direct = entry->native->UsesDirectRead() ?
                    PrepareDirectReadPage(entry_ram, entry->native->PredictReadAddress(state)) :
                    RgdsArm11::DirectReadPage{};
                if (entry->native->HasAlternateReadHint()) {
                    const auto current = entry->native->PredictReadAddress(state) & ~Memory::CITRA_PAGE_MASK;
                    const auto alternate = entry->native->PredictAlternateReadAddress(state);
                    if (current != (alternate & ~Memory::CITRA_PAGE_MASK)) {
                        const auto additional = PrepareDirectReadPage(entry_ram, alternate);
                        direct.alternate_data = additional.data;
                        direct.alternate_base = additional.base;
                        stats.native_direct_read_alternate_prepared += additional.data != nullptr;
                    }
                }
                ran = entry->native->Run(state, {&page, ReadLiteral, DeclineWrite},
                                         {&entry_ram, ReadEntryRam, DeclineWrite}, direct, &staged);
                if (!ran && entry->native->UsesDirectRead()) {
                    ++stats.native_direct_read_rejected;
                    stats.native_direct_read_rejected_no_page += !direct.data && !direct.alternate_data;
                }
            } else {
                ran = entry->native->Run(state);
            }
        }
        if (ran && (mode == Mode::Probe || packets) && stats.native_blocks % shadow_stride == 0 &&
            !CheckNative(stats, *entry, pages, start, state, staged)) {
            state = start;
            stop = Boundary::NativeCheck;
            break;
        }
        if (ran && staged.count && !CommitNativeStack(staged, entry_ram, system)) {
            ++stats.native_stack_rejected;
            state = start;
            ran = false;
        }
        if (ran) {
            timer.AddTicks(entry->ticks);
            if (entry->native->WritesVfpRegisters()) std::ranges::copy(state.s, legacy.ExtRegs().begin());
            if (entry->native->WritesFpscr()) legacy.SetFpscr(state.fpscr);
            stats.native_ticks += entry->ticks;
            ++stats.native_blocks;
            stats.native_instructions += entry->native->InstructionCount();
            stats.native_literal_blocks += entry->native->UsesLiteralReads();
            stats.native_entry_blocks += entry->native->UsesEntryRead();
            stats.native_entry_ldm_blocks += entry->native->UsesEntryBlockRead();
            stats.native_direct_read_blocks += entry->native->UsesDirectRead();
            stats.native_vfp_blocks += entry->native->UsesVfp();
            stats.native_tls_blocks += entry->native->UsesThreadPointer();
            stats.native_stack_blocks += entry->native->UsesStackStore();
            stats.native_stack_words += staged.count;
            stats.native_pc_load_blocks += entry->native->LoadsProgramCounter();
        } else {
            const auto result = mode == Mode::Hybrid ? candidate
                : Interpret(stats, cpu, legacy, timer, system, entry_ram, state);
            stop = result.boundary;
            if (mode == Mode::Hybrid && entry) {
                stop = entry->ticks > static_cast<u64>(remaining) ? Boundary::Budget : Boundary::Memory;
            }
            if (stop != Boundary::None) {
                instruction = result.instruction;
                if (packets && stop != Boundary::Budget && stop != Boundary::State &&
                    stop != Boundary::Code && stop != Boundary::NativeCheck) {
                    if (dirty) Commit(legacy, state);
                    dirty = false;
                    const auto step = RgdsArm11LegacyBudget::Run(
                        legacy, timer, RgdsArm11LegacyBudget::Cycles());
                    if (step.budget != 0) {
                        ++stats.legacy_packets;
                        stats.legacy_packet_ticks += step.elapsed;
                        stats.legacy_ticks += step.elapsed;
                        if (step.elapsed > step.budget) {
                            stats.legacy_packet_overrun_ticks += step.elapsed - step.budget;
                        }
                        if (stats.fallback_profile.Active()) {
                            stats.fallback_profile.Add(FallbackProfile::Path::Packet, unsigned(stop),
                                                       thumb, instruction, step.elapsed);
                        }
                        if (step.halt != Dynarmic::HaltReason{}) {
                            ++stats.legacy_packet_halts;
                            Stop(stats, stop, thumb, instruction);
                            return false;
                        }
                        if (step.elapsed != 0) {
                            Stop(stats, stop, thumb, instruction);
                            state = Capture(legacy);
                            if (!UserLittleEndian(state.cpsr) || process.vm_manager.page_table.get() != &pages ||
                                system.Kernel().GetCurrentProcess().get() != &process) return false;
                            stop = Boundary::Limit;
                            continue;
                        }
                    }
                }
                if (mode == Mode::Probe && legacy_steps < legacy_steps_per_slice &&
                    stop != Boundary::Budget && stop != Boundary::Supervisor &&
                    stop != Boundary::State && stop != Boundary::Code) {
                    if (const auto stepped = LegacyStep(stats, timer, legacy, process, pages, state, stop)) {
                        dirty = false;
                        ++legacy_steps;
                        Stop(stats, stop, thumb, instruction);
                        if (!*stepped) return false;
                        state = Capture(legacy);
                        if (!UserLittleEndian(state.cpsr) || process.vm_manager.page_table.get() != &pages ||
                            system.Kernel().GetCurrentProcess().get() != &process) return false;
                        stop = Boundary::Limit;
                        continue;
                    }
                }
                break;
            }
            stop = Boundary::Limit;
        }
        dirty = true;
    }
    if (dirty) Commit(legacy, state);
    stats.terminal_boundary = stop;
    Stop(stats, stop, thumb, instruction);
    return true;
}

// A Step result without other halt reasons permits the original Run to continue.
inline bool Shadow(Stats& stats, Core::Timing::Timer& timer, Dynarmic::A32::Jit& legacy,
                   const Kernel::Process& process, Memory::PageTable& pages) {
    ++stats.shadow_probes;
    auto expected = Capture(legacy);
    const u32 address = expected.r[15];
    const bool thumb = (expected.cpsr & 0x20) != 0;
    const unsigned width = thumb ? 2 : 4;
    u32 instruction{};
    if (!CodeLimit(process, address, width) || !ReadRam(&pages, address, width, instruction)) {
        return true;
    }
    // The two processors expose the old Thumb BL/BLX pair at different step boundaries.
    if (thumb && instruction >= 0xe800) return true;
    const u64 instruction_ticks = !thumb && !ArmConditionPassed(instruction >> 28, expected.cpsr)
                                      ? 1 : Core::TicksForInstruction(thumb, instruction);
    if (timer.GetDowncount() < static_cast<s64>(instruction_ticks)) return true;
    const RgdsArm11::Memory memory{&pages, ReadRam, DeclineWrite};
    const auto result = thumb ? RgdsArm11::StepThumb(expected, memory, static_cast<u16>(instruction))
                              : RgdsArm11::StepArm(expected, memory, instruction);
    if (result != RgdsArm11::StepResult::Executed) return true;

    const auto start = timer.GetTicks();
    const auto reason = legacy.Step();
    const u64 elapsed = timer.GetTicks() - start;
    stats.shadow_ticks += elapsed;
    if (reason != Dynarmic::HaltReason::Step) return false;
    stats.shadow_tick_mismatches += elapsed != instruction_ticks;

    const auto actual = Capture(legacy);
    ++stats.shadow_checked;
    if (!std::ranges::equal(expected.r, actual.r) || expected.cpsr != actual.cpsr) {
        if (++stats.shadow_mismatches <= 16) {
            unsigned reg = 0;
            while (reg < 16 && expected.r[reg] == actual.r[reg]) ++reg;
            std::fprintf(stderr, "RGDS ARM11 MISMATCH pc=%08x instruction=%08x thumb=%u "
                                 "reg=%u expected=%08x actual=%08x flags=%08x/%08x\n",
                         address, instruction, unsigned{thumb}, reg, reg < 16 ? expected.r[reg] : 0,
                         reg < 16 ? actual.r[reg] : 0, expected.cpsr, actual.cpsr);
        }
    }
    return true;
}

inline void Report(Stats& stats, unsigned core) {
    if (stats.runs % 128 != 0) return;
    using namespace std::chrono;
    const auto now = steady_clock::now();
    if (now - stats.last_report < milliseconds{500}) return;
    stats.last_report = now;
    stats.fallback_profile.Report(core, now);
    std::fprintf(stderr,
                 "RGDS ARM11 NEW us=%lld core=%u runs=%llu native_blocks=%llu "
                 "native_instructions=%llu native_ticks=%llu compiled_blocks=%llu cached_blocks=%llu "
                 "native_literal_blocks=%llu native_entry_blocks=%llu native_entry_ldm_blocks=%llu "
                 "entry_admitted=%llu entry_refused=%llu hot_threshold=%u hot_admissions=%llu native_evictions=%llu "
                 "interpreted_instructions=%llu interpreted_ticks=%llu interpreted_stores=%llu store_refused=%llu "
                 "interpreted_tls=%llu interpreted_vfp=%llu interpreted_pushes=%llu buffered_store_words=%llu "
                 "interpreted_exclusive_loads=%llu interpreted_exclusive_stores=%llu interpreted_exclusive_lost=%llu "
                 "shadow_probes=%llu shadow_checked=%llu shadow_ticks=%llu shadow_mismatches=%llu "
                 "shadow_tick_mismatches=%llu "
                 "legacy_dispatches=%llu legacy_ticks=%llu "
                 "legacy_steps=%llu legacy_step_ticks=%llu legacy_step_halts=%llu "
                 "legacy_packets=%llu legacy_packet_ticks=%llu legacy_packet_halts=%llu "
                 "legacy_packet_overrun_ticks=%llu native_pc_load_blocks=%llu "
                 "native_check_samples=%llu native_check_unavailable=%llu native_check_mismatches=%llu "
                 "native_direct_read_blocks=%llu native_direct_read_rejected=%llu native_vfp_blocks=%llu "
                 "native_tls_blocks=%llu native_stack_blocks=%llu native_stack_words=%llu "
                 "native_stack_rejected=%llu native_direct_read_rejected_no_page=%llu "
                 "native_direct_read_alternate_prepared=%llu\n",
                 static_cast<long long>(duration_cast<microseconds>(now.time_since_epoch()).count()),
                 core, static_cast<unsigned long long>(stats.runs),
                 static_cast<unsigned long long>(stats.native_blocks),
                 static_cast<unsigned long long>(stats.native_instructions),
                 static_cast<unsigned long long>(stats.native_ticks),
                 static_cast<unsigned long long>(stats.compiled_blocks),
                 static_cast<unsigned long long>(stats.cached_blocks),
                 static_cast<unsigned long long>(stats.native_literal_blocks),
                 static_cast<unsigned long long>(stats.native_entry_blocks),
                 static_cast<unsigned long long>(stats.native_entry_ldm_blocks),
                 static_cast<unsigned long long>(stats.entry_admitted),
                 static_cast<unsigned long long>(stats.entry_refused),
                 HotAdmissionEnabled() ? HotThreshold() : 0,
                 static_cast<unsigned long long>(stats.hot_admissions),
                 static_cast<unsigned long long>(stats.native_evictions),
                 static_cast<unsigned long long>(stats.interpreted_instructions),
                 static_cast<unsigned long long>(stats.interpreted_ticks),
                 static_cast<unsigned long long>(stats.interpreted_stores),
                 static_cast<unsigned long long>(stats.store_refused),
                 static_cast<unsigned long long>(stats.interpreted_tls),
                 static_cast<unsigned long long>(stats.interpreted_vfp),
                 static_cast<unsigned long long>(stats.interpreted_pushes),
                 static_cast<unsigned long long>(stats.buffered_store_words),
                 static_cast<unsigned long long>(stats.interpreted_exclusive_loads),
                 static_cast<unsigned long long>(stats.interpreted_exclusive_stores),
                 static_cast<unsigned long long>(stats.interpreted_exclusive_lost),
                 static_cast<unsigned long long>(stats.shadow_probes),
                 static_cast<unsigned long long>(stats.shadow_checked),
                 static_cast<unsigned long long>(stats.shadow_ticks),
                 static_cast<unsigned long long>(stats.shadow_mismatches),
                 static_cast<unsigned long long>(stats.shadow_tick_mismatches),
                 static_cast<unsigned long long>(stats.legacy_dispatches),
                 static_cast<unsigned long long>(stats.legacy_ticks),
                 static_cast<unsigned long long>(stats.legacy_steps),
                 static_cast<unsigned long long>(stats.legacy_step_ticks),
                 static_cast<unsigned long long>(stats.legacy_step_halts),
                 static_cast<unsigned long long>(stats.legacy_packets),
                 static_cast<unsigned long long>(stats.legacy_packet_ticks),
                 static_cast<unsigned long long>(stats.legacy_packet_halts),
                 static_cast<unsigned long long>(stats.legacy_packet_overrun_ticks),
                 static_cast<unsigned long long>(stats.native_pc_load_blocks),
                 static_cast<unsigned long long>(stats.native_check_samples),
                 static_cast<unsigned long long>(stats.native_check_unavailable),
                 static_cast<unsigned long long>(stats.native_check_mismatches),
                 static_cast<unsigned long long>(stats.native_direct_read_blocks),
                 static_cast<unsigned long long>(stats.native_direct_read_rejected),
                 static_cast<unsigned long long>(stats.native_vfp_blocks),
                 static_cast<unsigned long long>(stats.native_tls_blocks),
                 static_cast<unsigned long long>(stats.native_stack_blocks),
                 static_cast<unsigned long long>(stats.native_stack_words),
                 static_cast<unsigned long long>(stats.native_stack_rejected),
                 static_cast<unsigned long long>(stats.native_direct_read_rejected_no_page),
                 static_cast<unsigned long long>(stats.native_direct_read_alternate_prepared));

    const auto count = [&stats](Boundary item) {
        return static_cast<unsigned long long>(stats.boundaries[static_cast<unsigned>(item)]);
    };
    if (SelectedMode() == Mode::Hybrid || SelectedMode() == Mode::Mixed || SelectedMode() == Mode::Probe ||
        SelectedMode() == Mode::Packet) {
        const auto arm = std::ranges::max_element(stats.unsupported_arm);
        const auto thumb = std::ranges::max_element(stats.unsupported_thumb);
        const auto arm_count = std::accumulate(stats.unsupported_arm.begin(),
                                               stats.unsupported_arm.end(), 0ull);
        const auto thumb_count = std::accumulate(stats.unsupported_thumb.begin(),
                                                 stats.unsupported_thumb.end(), 0ull);
        const auto& b2 = stats.unsupported_immediate_transfer;
        std::fprintf(stderr,
                     "RGDS ARM11 BOUNDARY us=%lld core=%u code=%llu unsupported=%llu timing=%llu "
                     "budget=%llu memory=%llu supervisor=%llu state=%llu limit=%llu "
                     "native_check=%llu cold=%llu "
                     "arm_unknown=%llu thumb_unknown=%llu "
                     "arm_top=%td arm_top_count=%llu thumb_top=%td thumb_top_count=%llu "
                     "arm_b2_store=%llu arm_b2_load_indexed=%llu arm_b2_load_pc_dest=%llu "
                     "arm_b2_load_literal=%llu arm_b2_load_plain=%llu arm_b4_load=%llu arm_b4_store=%llu\n",
                     static_cast<long long>(duration_cast<microseconds>(now.time_since_epoch()).count()),
                     core, count(Boundary::Code), count(Boundary::Unsupported), count(Boundary::Timing),
                     count(Boundary::Budget), count(Boundary::Memory), count(Boundary::Supervisor),
                     count(Boundary::State), count(Boundary::Limit), count(Boundary::NativeCheck),
                     count(Boundary::Cold),
                     arm_count, thumb_count,
                     arm - stats.unsupported_arm.begin(), static_cast<unsigned long long>(*arm),
                     thumb - stats.unsupported_thumb.begin(), static_cast<unsigned long long>(*thumb),
                     static_cast<unsigned long long>(b2[0]), static_cast<unsigned long long>(b2[1]),
                     static_cast<unsigned long long>(b2[2]), static_cast<unsigned long long>(b2[3]),
                     static_cast<unsigned long long>(b2[4]),
                     static_cast<unsigned long long>(stats.unsupported_block_load),
                     static_cast<unsigned long long>(stats.unsupported_block_store));
    }
}

inline void Run(Core::ARM_Interface& cpu, Core::System& system, Dynarmic::A32::Jit& legacy,
                const std::shared_ptr<Memory::PageTable>& pages) {
    static thread_local std::array<Stats, 4> cores;
    const auto mode = SelectedMode();
    auto& timer = cpu.GetTimer();
    Stats& stats = cores.at(cpu.GetID());
    ++stats.runs;
    stats.terminal_boundary = Boundary::None;
    bool resume_legacy = true;
    const bool shadow_sample = mode == Mode::Shadow && stats.runs % shadow_stride == 1;
    // Restrict this test path to little-endian user mode. Exceptions and supervisor
    // execution remain in the reference CPU. Compare guest cycles at stock clock.
    const bool run_new = mode == Mode::Hybrid || mode == Mode::Mixed || mode == Mode::Probe ||
                         mode == Mode::Packet;
    if ((run_new || shadow_sample) && !stats.disabled_after_mismatch && pages && timer.GetDowncount() > 0 &&
        Settings::values.cpu_clock_percentage.GetValue() == 100 &&
        UserLittleEndian(legacy.Cpsr())) {
        const auto process = system.Kernel().GetCurrentProcess();
        if (process && process->vm_manager.page_table == pages) {
            if (shadow_sample) {
                resume_legacy = Shadow(stats, timer, legacy, *process, *pages);
            } else {
                resume_legacy = RunNewPrefix(stats, cpu, timer, legacy, system, *process, *pages, mode);
            }
        } else if (run_new) {
            stats.terminal_boundary = Boundary::State;
            Stop(stats, Boundary::State, false);
        }
    } else if (run_new) {
        stats.terminal_boundary = timer.GetDowncount() <= 0 ? Boundary::Budget : Boundary::State;
        Stop(stats, stats.terminal_boundary, false);
    }
    if (resume_legacy && (mode == Mode::Baseline || timer.GetDowncount() > 0)) {
        const bool profile = stats.fallback_profile.Active();
        bool thumb = false;
        std::optional<u32> word;
        if (profile && pages) {
            thumb = (legacy.Cpsr() & 0x20) != 0;
            u32 value{};
            if (ReadRam(pages.get(), legacy.Regs()[15], thumb ? 2 : 4, value)) word = value;
        }
        const auto start = timer.GetTicks();
        legacy.Run();
        const auto elapsed = timer.GetTicks() - start;
        ++stats.legacy_dispatches;
        stats.legacy_ticks += elapsed;
        if (profile) {
            stats.fallback_profile.Add(FallbackProfile::Path::Slice, unsigned(stats.terminal_boundary),
                                       thumb, word, elapsed);
        }
    }
    Report(stats, cpu.GetID());
}

} // namespace RgdsArm11Harness
