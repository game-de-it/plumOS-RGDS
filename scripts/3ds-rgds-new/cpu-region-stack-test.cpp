// SPDX-License-Identifier: 0BSD
#include <array>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>

#include "dynarmic/interface/A32/a32.h"

namespace {

using Dynarmic::A32::Jit;
using Dynarmic::A32::UserConfig;
using std::uint32_t;
using std::uint64_t;

constexpr uint32_t Entry = 0x1000;
constexpr uint32_t PageSize = 4096;
constexpr uint32_t StackPage = 2;
using PageTable = std::array<uint8_t*, UserConfig::NUM_PAGE_TABLE_ENTRIES>;

class Machine final : public Dynarmic::A32::UserCallbacks {
public:
    Machine() : pages(std::make_unique<PageTable>()) {
        for (unsigned page = 1; page < 4; ++page) {
            (*pages)[page] = memory.data() + page * PageSize;
        }
        for (uint32_t address = 0x1800; address < memory.size(); ++address) {
            memory[address] = static_cast<uint8_t>(address * 11 + (address >> 7));
        }
    }

    std::optional<uint32_t> MemoryReadCode(uint32_t address) override {
        if (address < Entry || address >= Entry + PageSize) {
            return std::nullopt;
        }
        return Read<uint32_t>(address);
    }

    uint8_t MemoryRead8(uint32_t address) override {
        ++read_callbacks;
        return Read<uint8_t>(address);
    }
    uint16_t MemoryRead16(uint32_t address) override {
        ++read_callbacks;
        return Read<uint16_t>(address);
    }
    uint32_t MemoryRead32(uint32_t address) override {
        ++read_callbacks;
        return Read<uint32_t>(address);
    }
    uint64_t MemoryRead64(uint32_t address) override {
        ++read_callbacks;
        return Read<uint64_t>(address);
    }
    void MemoryWrite8(uint32_t, uint8_t) override { std::abort(); }
    void MemoryWrite16(uint32_t, uint16_t) override { std::abort(); }
    void MemoryWrite32(uint32_t, uint32_t) override { std::abort(); }
    void MemoryWrite64(uint32_t, uint64_t) override { std::abort(); }
    void InterpreterFallback(uint32_t, size_t) override { std::abort(); }
    void ExceptionRaised(uint32_t pc, Dynarmic::A32::Exception exception) override {
        std::fprintf(stderr, "Unexpected exception %u at %08x\n", static_cast<unsigned>(exception), pc);
        std::abort();
    }
    void CallSVC(uint32_t swi) override {
        svc = swi;
        jit->HaltExecution();
    }
    void AddTicks(uint64_t ticks) override {
        consumed += ticks;
        budget = ticks >= budget ? 0 : budget - ticks;
    }
    uint64_t GetTicksRemaining() override { return budget; }
    uint64_t GetTicksForCode(bool, uint32_t address, uint32_t) override { return (address & 4) ? 3 : 2; }

    template <typename T>
    T Read(uint32_t address) const {
        uint64_t value = 0;
        for (size_t i = 0; i < sizeof(T); ++i) {
            value |= uint64_t{memory.at(address + i)} << (8 * i);
        }
        return static_cast<T>(value);
    }

    void Instruction(uint32_t address, uint32_t word) {
        for (size_t i = 0; i < sizeof(word); ++i) {
            memory.at(address + i) = static_cast<uint8_t>(word >> (8 * i));
        }
    }

    void Run(const char* name, uint32_t sp, uint64_t ticks, bool mapped = true) {
        (*pages)[StackPage] = mapped ? memory.data() + StackPage * PageSize : nullptr;
        consumed = 0;
        budget = ticks;
        svc = 0;
        read_callbacks = 0;
        jit->Regs().fill(0x12345678);
        jit->Regs()[13] = sp;
        jit->Regs()[15] = Entry;
        jit->SetCpsr(0x10);
        const auto halt = jit->Run();
        std::printf("%s sp=%08x budget=%" PRIu64 " ticks=%" PRIu64 " remaining=%" PRIu64
                    " flags=%08x svc=%u halt=%u callbacks=%u",
                    name, sp, ticks, consumed, budget, jit->Cpsr(), svc, static_cast<unsigned>(halt), read_callbacks);
        for (uint32_t reg : jit->Regs()) {
            std::printf(" %08x", reg);
        }
        std::printf("\n");
    }

    Jit* jit = nullptr;
    const std::unique_ptr<PageTable> pages;

private:
    std::array<uint8_t, 4 * PageSize> memory{};
    uint64_t consumed = 0;
    uint64_t budget = 0;
    uint32_t svc = 0;
    unsigned read_callbacks = 0;
};

constexpr uint32_t Branch(uint32_t address, uint32_t target) {
    return 0xea000000 | (((target - address - 8) >> 2) & 0x00ffffff);
}

}  // namespace

int main() {
    Machine machine;
    machine.Instruction(0x1000, 0xe51d1004); // ldr r1,[sp,#-4]
    machine.Instruction(0x1004, Branch(0x1004, 0x1010));
    machine.Instruction(0x1010, 0xe59d2004); // ldr r2,[sp,#4]
    machine.Instruction(0x1014, 0xe0813002); // add r3,r1,r2
    machine.Instruction(0x1018, Branch(0x1018, 0x1020));
    machine.Instruction(0x1020, 0xef000081);

    Jit jit({.callbacks = &machine, .arch_version = Dynarmic::A32::ArchVersion::v6K,
             .page_table = machine.pages.get(), .detect_misaligned_access_via_page_table = 32});
    machine.jit = &jit;
    machine.Run("mapped", 0x2200, 64);
    machine.Run("unaligned", 0x2201, 64);
    machine.Run("low-page-edge", 0x2000, 64);
    machine.Run("high-page-edge", 0x2ffc, 64);
    machine.Run("unmapped-page", 0x2200, 64, false);
    for (uint64_t budget = 1; budget <= 15; ++budget) {
        machine.Run("deadline", 0x2200, budget);
    }

    machine.Instruction(0x1000, 0xe24dd004); // sub sp,sp,#4
    machine.Instruction(0x1004, 0xe51d1004); // ldr r1,[sp,#-4] after SP change
    machine.Instruction(0x1008, Branch(0x1008, 0x1010));
    jit.InvalidateCacheRange(0x1000, 12);
    machine.Run("stack-updated", 0x2200, 64);
}
