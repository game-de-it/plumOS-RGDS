// SPDX-License-Identifier: 0BSD

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <optional>
#include <string_view>

#include "dynarmic/interface/A32/a32.h"

using Dynarmic::A32::Jit;
using std::uint32_t;
using std::uint64_t;

namespace {

constexpr uint32_t Entry = 0x1000;
constexpr uint32_t PageSize = 0x1000;

class Machine final : public Dynarmic::A32::UserCallbacks {
public:
    std::optional<uint32_t> MemoryReadCode(uint32_t address) override {
        if (address < Entry || address > Entry + PageSize - 4) {
            return std::nullopt;
        }
        return Read<uint32_t>(address);
    }

    uint8_t MemoryRead8(uint32_t address) override { return Read<uint8_t>(address); }
    uint16_t MemoryRead16(uint32_t address) override { return Read<uint16_t>(address); }
    uint32_t MemoryRead32(uint32_t address) override { return Read<uint32_t>(address); }
    uint64_t MemoryRead64(uint32_t address) override { return Read<uint64_t>(address); }

    void MemoryWrite8(uint32_t address, uint8_t value) override { Write(address, value); }
    void MemoryWrite16(uint32_t address, uint16_t value) override { Write(address, value); }
    void MemoryWrite32(uint32_t address, uint32_t value) override { Write(address, value); }
    void MemoryWrite64(uint32_t address, uint64_t value) override { Write(address, value); }

    void InterpreterFallback(uint32_t, size_t) override { std::abort(); }
    void ExceptionRaised(uint32_t pc, Dynarmic::A32::Exception exception) override {
        std::fprintf(stderr, "Unexpected guest exception %u at %08x\n",
                     static_cast<unsigned>(exception), pc);
        std::abort();
    }

    void CallSVC(uint32_t swi) override {
        last_svc = swi;
        jit->HaltExecution();
    }

    void AddTicks(uint64_t ticks) override {
        elapsed += ticks;
        budget = ticks >= budget ? 0 : budget - ticks;
    }

    uint64_t GetTicksRemaining() override { return budget; }

    uint64_t GetTicksForCode(bool, uint32_t address, uint32_t) override {
        // Different costs detect accidental instruction counting in a region.
        return ((address >> 1) & 3) + 1;
    }

    template <typename T>
    void Load(uint32_t address, std::initializer_list<T> words) {
        for (auto instruction : words) {
            Write(address, instruction);
            address += sizeof(T);
        }
    }

    void Run(const char* test, uint64_t ticks, uint32_t r0, bool thumb = false) {
        budget = ticks;
        elapsed = 0;
        last_svc = 0;
        jit->Regs().fill(0x10203040);
        jit->Regs()[0] = r0;
        jit->Regs()[13] = 0x1fd0;
        jit->Regs()[15] = Entry;
        jit->SetCpsr(thumb ? 0x30 : 0x10);
        const auto halt = jit->Run();
        std::printf("%s %llu %llu %llu %u %u %08x", test,
                    static_cast<unsigned long long>(ticks),
                    static_cast<unsigned long long>(elapsed),
                    static_cast<unsigned long long>(budget), last_svc,
                    static_cast<unsigned>(halt), jit->Cpsr());
        for (uint32_t value : jit->Regs()) {
            std::printf(" %08x", value);
        }
        std::printf(" %08x\n", Read<uint32_t>(0x1fd0));
    }

    Jit* jit{};

private:
    template <typename T>
    T Read(uint32_t address) {
        T word = 0;
        for (size_t i = 0; i < sizeof(T); ++i) {
            word |= static_cast<uint64_t>(bytes.at(address - Entry + i)) << (8 * i);
        }
        return word;
    }

    template <typename T>
    void Write(uint32_t address, T word) {
        for (size_t i = 0; i < sizeof(T); ++i) {
            bytes.at(address - Entry + i) = static_cast<uint8_t>(word >> (8 * i));
        }
    }

    std::array<uint8_t, PageSize> bytes{};
    uint64_t elapsed{};
    uint64_t budget{};
    uint32_t last_svc{};
};

uint32_t Branch(uint32_t address, uint32_t target, uint32_t condition = 0xe) {
    return (condition << 28) | 0x0a000000 | (((target - address - 8) >> 2) & 0x00ffffff);
}

Dynarmic::A32::UserConfig Config(Machine& machine) {
    Dynarmic::A32::UserConfig config{.callbacks = &machine,
                                    .arch_version = Dynarmic::A32::ArchVersion::v6K};
#ifdef RGDS_CPU_NATIVE_CACHE_FIXTURE
    config.rgds_native_cache = true;
#endif
    return config;
}

void Arm() {
    Machine machine;
    machine.Load<uint32_t>(0x1000, {0xe2901000, Branch(0x1004, 0x1010)}); // adds r1,r0,#0
    machine.Load<uint32_t>(0x1010, {0xe2212002, Branch(0x1014, 0x1020)}); // eor r2,r1,#2
    machine.Load<uint32_t>(0x1020, {0xe2823005, Branch(0x1024, 0x1030, 0x0)});
    machine.Load<uint32_t>(0x1028, {0xef000023});
    machine.Load<uint32_t>(0x1030, {0xef000042});
    Jit jit(Config(machine));
    machine.jit = &jit;

    for (auto input : {0u, 0xffffffffu, 0x80000000u, 17u}) {
        // Force each short deadline with the same cache as the unrestricted run.
        machine.Run("arm", 64, input);
        for (uint64_t budget = 1; budget <= 13; ++budget) {
            machine.Run("arm", budget, input);
        }
    }

    // Invalidate the second block, not the entry of the cached region.
    machine.Load<uint32_t>(0x1010, {0xe2212007});
    jit.InvalidateCacheRange(0x1010, 4);
    machine.Run("invalidate-tail", 64, 0);

    // Exercise the ordinary side-effecting path following a pure block.
    machine.Load<uint32_t>(0x1020, {0xe58d2000, 0xe59d3000, 0xef000081}); // str/ldr sp
    jit.InvalidateCacheRange(0x1020, 12);
    machine.Run("memory-fallback", 64, 0x1234);
}

void Thumb() {
    Machine machine;
    machine.Load<uint16_t>(0x1000, {0x2007, 0xe005}); // movs r0,#7; b 0x1010
    machine.Load<uint16_t>(0x1010, {0x3003, 0xe005}); // adds r0,#3; b 0x1020
    machine.Load<uint16_t>(0x1020, {0xdf90});
    Jit jit(Config(machine));
    machine.jit = &jit;
    machine.Run("thumb", 64, 0, true);
    for (uint64_t budget = 1; budget <= 12; ++budget) {
        machine.Run("thumb", budget, 0, true);
    }
}

void Poll() {
    Machine machine;
    machine.Load<uint16_t>(0x1000, {0x9800, 0x2800, 0xd0fc, 0xdf01});
    Jit jit(Config(machine));
    machine.jit = &jit;
    machine.Run("poll-pending", 64, 0, true);
    machine.MemoryWrite32(0x1fd0, 1);
    machine.Run("poll-ready", 64, 0, true);
}

// Exercise a cached call and return, memory callbacks, and invalidation at a
// callee address while retaining the caller's generated block.
void NativeLinks(bool unrecorded_callee) {
    Machine machine;
    machine.Load<uint32_t>(0x1000, {Branch(0x1000, 0x1100) | 0x01000000, 0xe3a04077, 0xef000051});
    machine.Load<uint32_t>(0x1100, {0xe2800053, 0xe59d2000, 0xe0225000, 0xe58d5004, 0xe12fff1e});
    machine.Load<uint32_t>(0x1fd0, {0x11223344});
    Jit jit(Config(machine));
    machine.jit = &jit;

    for (uint64_t budget : {64u, 7u, 11u, 20u, 64u}) {
        machine.Run("linked-call", budget, 0x642);
        std::printf("linked-write %08x\n", machine.MemoryRead32(0x1fd4));
    }

    machine.Load<uint32_t>(0x1100, {unrecorded_callee ? 0xe2800061u : 0xe2800055u});
    jit.InvalidateCacheRange(0x1100, 4);
    machine.Run("invalidate-callee", 64, 0x642);
    std::printf("linked-write %08x\n", machine.MemoryRead32(0x1fd4));

    // Clear the in-process cache before replaying the unchanged call graph.
    // This catches stale relocation pointers and stale return predictions.
    jit.ClearCache();
    machine.Load<uint32_t>(0x1100, {0xe2800053});
    machine.Run("reload-link", 64, 0x642);
    std::printf("linked-write %08x\n", machine.MemoryRead32(0x1fd4));
}

} // namespace

int main(int argc, char** argv) {
    Arm();
    Thumb();
    Poll();
    if (argc == 2) {
        const auto option = std::string_view(argv[1]);
        if (option == "--native-cache" || option == "--native-cache-mutation") {
            NativeLinks(option == "--native-cache-mutation");
        }
    }
}
