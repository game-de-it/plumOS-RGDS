// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <string_view>

#include "core/memory.h"
#include "dynarmic/interface/A32/a32.h"

namespace {

constexpr u32 Entry = 0x1000;
constexpr u32 BoundaryEntry = 0x1100;
constexpr u32 Base = 0xff000000;
constexpr u32 Next = Base + Memory::CITRA_PAGE_SIZE;
constexpr u32 Alias = 0x50000000;
constexpr u32 Off = Memory::CITRA_PAGE_BITS;
constexpr u32 Mask = Memory::CITRA_PAGE_MASK;
constexpr std::array BasicCode{
    0xe5c01000u, // strb r1, [r0]
    0xe5d03000u, // ldrb r3, [r0]
    0xe1c020b2u, // strh r2, [r0, #2]
    0xe1d040b2u, // ldrh r4, [r0, #2]
    0xe5806004u, // str r6, [r0, #4]
    0xe5905004u, // ldr r5, [r0, #4]
    0xef000031u, // svc #0x31
};
constexpr std::array BoundaryCode{
    0xe5806000u, // str r6, [r0]
    0xe5905000u, // ldr r5, [r0]
    0xef000031u, // svc #0x31
};

void Check(bool valid, const char* reason) {
    if (!valid) {
        std::fprintf(stderr, "%s\n", reason);
        std::abort();
    }
}

class Machine final : public Dynarmic::A32::UserCallbacks {
public:
    explicit Machine(bool biased) {
        pages->Clear();
        CopyCode(*code, Entry, BasicCode);
        CopyCode(*code, BoundaryEntry, BoundaryCode);
        Map(Entry, code);
        Map(Base, first);
        Map(Next, second);
        Map(Alias, first);
        for (u32 location : {Base, Next, Alias}) {
            callbacks.emplace(location, std::make_shared<BufferMem>(Memory::CITRA_PAGE_SIZE));
        }

        auto* table = biased ? pages->GetAbsolutePointerArray() : &pages->GetPointerArray();
        Check(table != nullptr, "page table allocation failed");
        if (biased) {
            Check(table != &pages->GetPointerArray(), "biased table is not independent");
        }
        Dynarmic::A32::UserConfig config{.callbacks = this,
                                        .arch_version = Dynarmic::A32::ArchVersion::v6K};
        config.page_table = table;
        config.absolute_offset_page_table = biased;
        config.detect_misaligned_access_via_page_table = 8 | 16 | 32 | 64;
        config.only_detect_misalignment_via_page_table_on_page_boundary = true;
#ifdef RGDS_CPU_NATIVE_CACHE_FIXTURE
        config.rgds_native_cache = true;
        config.rgds_native_cache_plain_page_table = !biased;
#endif
        cpu = std::make_unique<Dynarmic::A32::Jit>(config);
    }

    std::optional<u32> MemoryReadCode(u32 address) override {
        ++code_read_calls;
        if (address < Entry || address > Entry + Mask - 3) {
            return std::nullopt;
        }
        const u8* backing = pages->GetPointerArray()[Entry >> Off];
        if (!backing) {
            backing = code->GetPtr();
        }
        u32 value = 0;
        for (size_t byte = 0; byte < sizeof(value); ++byte) {
            value |= u32{backing[(address & Mask) + byte]} << (byte * 8);
        }
        return value;
    }

    u8 MemoryRead8(u32 address) override { return Read<u8>(address); }
    u16 MemoryRead16(u32 address) override { return Read<u16>(address); }
    u32 MemoryRead32(u32 address) override { return Read<u32>(address); }
    u64 MemoryRead64(u32 address) override { return Read<u64>(address); }
    void MemoryWrite8(u32 address, u8 value) override { Write(address, value); }
    void MemoryWrite16(u32 address, u16 value) override { Write(address, value); }
    void MemoryWrite32(u32 address, u32 value) override { Write(address, value); }
    void MemoryWrite64(u32 address, u64 value) override { Write(address, value); }

    void InterpreterFallback(u32, size_t) override { std::abort(); }
    void ExceptionRaised(u32 pc, Dynarmic::A32::Exception exception) override {
        std::fprintf(stderr, "guest exception %u at %08x\n", static_cast<unsigned>(exception), pc);
        std::abort();
    }
    void CallSVC(u32 id) override {
        Check(id == 0x31, "wrong guest SVC");
        saw_svc = true;
        cpu->HaltExecution();
    }
    void AddTicks(u64 ticks) override { elapsed += ticks; }
    u64 GetTicksRemaining() override { return budget - std::min(budget, elapsed); }

    void Exercise(bool mutate_code) {
        Run("ordinary-page", Entry, Base + 0x10, 0x1234a6de, 0);
        Check(At(first, 0x14) == 0xde, "mapped store did not reach the first host page");
        Run("shared-page-alias", Entry, Alias + 0x10, 0x1234a62b, 0);
        Check(At(first, 0x14) == 0x2b, "aliased store did not reach the same host page");

        Run("end-of-page-aligned", BoundaryEntry, Base + Mask - 3, 0xa1b2c37b, 0);
        Check(At(first, Mask - 3) == 0x7b, "aligned last word used the wrong host page");
        Run("cross-page", BoundaryEntry, Base + Mask, 0xa1b2c34d, 2);
        Check(At(first, Mask) == 0x4d && At(second, 0) == 0xc3,
              "cross-boundary callback did not touch both pages");

        // Rasteriser and watchpoint transitions use the same pointer clear/remap
        // route as unmapping. These operations reuse the already generated code.
        pages->pointers[Base >> Off] = nullptr;
        Run("disabled-page", Entry, Base + 0x10, 0x1234a691, 6);
        Check(At(first, 0x14) == 0x2b && At(callbacks.at(Base), 0x14) == 0x91,
              "disabled pointer missed the callback or wrote to stale memory");

        Map(Base, second);
        Run("remapped-page", Entry, Base + 0x10, 0x1234a6e3, 0);
        Check(At(first, 0x14) == 0x2b && At(second, 0x14) == 0xe3,
              "remapped store reached stale backing memory");

        auto relocated_code = std::make_shared<BufferMem>(Memory::CITRA_PAGE_SIZE);
        relocated_code->Vector() = code->Vector();
        if (mutate_code) {
            // r7 contains the same data as r1. Cache validation must reject this
            // opcode change even though the architectural result stays equal.
            CopyCode(*relocated_code, Entry, std::array{0xe5c07000u});
        }
        Map(Entry, relocated_code);
        Run("remapped-code-page", Entry, Base + 0x10, 0x1234a6e3, 0, true);

        pages->Clear();
        Run("cleared-table", Entry, Alias + 0x10, 0x1234a628, 6);
        Check(At(first, 0x14) == 0x2b && At(callbacks.at(Alias), 0x14) == 0x28,
              "cleared alias missed the callback or wrote to stale memory");

        Map(Base, first);
        Run("reset-jit-cache", Entry, Base + 0x10, 0x1234a6fb, 0, true);
        Check(At(first, 0x14) == 0xfb, "cache reload selected the wrong page");
    }

private:
    template <size_t N>
    static void CopyCode(BufferMem& buffer, u32 start, const std::array<u32, N>& instructions) {
        size_t offset = start & Mask;
        for (u32 instruction : instructions) {
            for (size_t byte = 0; byte < sizeof(instruction); ++byte) {
                buffer.Vector().at(offset++) = static_cast<u8>(instruction >> (byte * 8));
            }
        }
    }

    void Map(u32 address, const std::shared_ptr<BufferMem>& buffer) {
        pages->pointers[address >> Off] = MemoryRef(buffer);
    }

    static u8 At(const std::shared_ptr<BufferMem>& buffer, size_t offset) {
        return buffer->Vector().at(offset);
    }

    u8& At(u32 address) {
        const auto& raw = pages->GetPointerArray();
        if (u8* pointer = raw[address >> Off]) {
            return pointer[address & Mask];
        }
        return callbacks.at(address & ~Mask)->Vector().at(address & Mask);
    }

    template <typename T>
    T Read(u32 address) {
        ++read_calls;
        u64 output = 0;
        for (size_t i = 0; i < sizeof(T); ++i) {
            output |= u64{At(address + static_cast<u32>(i))} << (i * 8);
        }
        return static_cast<T>(output);
    }

    template <typename T>
    void Write(u32 address, T value) {
        ++write_calls;
        for (size_t i = 0; i < sizeof(T); ++i) {
            At(address + static_cast<u32>(i)) = static_cast<u8>(value >> (i * 8));
        }
    }

    void Run(const char* name, u32 pc, u32 address, u32 value, unsigned expected, bool clear_jit = false) {
        if (clear_jit) {
            cpu->ClearCache();
        }
        saw_svc = false;
        read_calls = 0;
        write_calls = 0;
        code_read_calls = 0;
        elapsed = 0;
        auto& regs = cpu->Regs();
        regs.fill(0);
        regs[0] = address;
        regs[1] = 0xbau;
        regs[2] = 0x1203u;
        regs[6] = value;
        regs[7] = regs[1];
        regs[15] = pc;
        cpu->SetCpsr(0x10);
        cpu->Run();
        Check(saw_svc && read_calls + write_calls == expected, "unexpected MMIO fallback or halt");
        Check(regs[5] == value, "32-bit load/store values differ");
        if (pc == Entry) {
            Check(regs[3] == 0xbau && regs[4] == 0x1203u, "byte/halfword read differs");
        }
        std::printf("%s addr=%08x value=%08x read_fallback=%u write_fallback=%u cycles=%llu\n",
                    name, address, regs[5], read_calls, write_calls,
                    static_cast<unsigned long long>(elapsed));
        std::fprintf(stderr, "%s code_reads=%u\n", name, code_read_calls);
    }

    static constexpr u64 budget = 96;
    std::unique_ptr<Memory::PageTable> pages = std::make_unique<Memory::PageTable>();
    std::shared_ptr<BufferMem> first = std::make_shared<BufferMem>(Memory::CITRA_PAGE_SIZE);
    std::shared_ptr<BufferMem> second = std::make_shared<BufferMem>(Memory::CITRA_PAGE_SIZE);
    std::shared_ptr<BufferMem> code = std::make_shared<BufferMem>(Memory::CITRA_PAGE_SIZE);
    std::map<u32, std::shared_ptr<BufferMem>> callbacks;
    std::unique_ptr<Dynarmic::A32::Jit> cpu;
    u64 elapsed{};
    unsigned read_calls{};
    unsigned write_calls{};
    unsigned code_read_calls{};
    bool saw_svc{};
};

} // namespace

int main(int argc, char** argv) {
    Check(argc == 2 || argc == 3, "pass regular or biased, with optional code mutation");
    const std::string_view mode = argv[1];
    Check(mode == "regular" || mode == "biased", "pass regular or biased");
    Machine machine(mode == "biased");
    const bool mutate_code = argc == 3 && std::string_view(argv[2]) == "code-mutation";
    machine.Exercise(mutate_code);
}
