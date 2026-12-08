#include "clock.h"
#include "cpu.h"
#include "machine.h"

#include <array>
#include <bit>
#include <cfenv>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace RgdsArm11;
using Word = std::uint32_t;

void Check(bool test, std::string_view description) {
    if (!test) {
        throw std::runtime_error(std::string(description));
    }
}

void TestClock() {
    Clock clock;
    std::vector<Clock::Tick> woken, delivered;
    Clock::Tick second_core_ticks{};
    const auto core = clock.AddCore([&](Clock::Tick budget) {
        woken.push_back(clock.Now());
        Check(budget == 1, "same-cycle core shares the dispatch horizon");
        return Clock::Slice{1, true};
    });
    clock.AddCore([&](Clock::Tick budget) {
        second_core_ticks += budget;
        return Clock::Slice{budget};
    });
    clock.Schedule(5, [&](Clock& guest) {
        delivered.push_back(50);
        guest.Wake(core);
        guest.Schedule(7, [&](Clock& queued) { delivered.push_back(queued.Now() * 10); });
    });
    clock.Schedule(5, [&](Clock&) { delivered.push_back(51); });
    clock.Schedule(11, [&](Clock& guest) { guest.Wake(core); });
    clock.RunUntil(11);
    Check(clock.Now() == 11 && second_core_ticks == 11, "clock reaches requested deadline");
    Check(woken == std::vector<Clock::Tick>{0, 5}, "sleeping core waits for interrupt");
    Check(delivered == std::vector<Clock::Tick>{50, 51, 70}, "stable event ordering");
    clock.RunUntil(12);
    Check(woken == std::vector<Clock::Tick>{0, 5, 11}, "event at previous boundary wakes core");

    Clock idle;
    Clock::Tick interrupt_time{};
    idle.Schedule(1'000'000, [&](Clock& guest) { interrupt_time = guest.Now(); });
    idle.RunUntil(2'000'000);
    Check(interrupt_time == 1'000'000 && idle.Now() == 2'000'000, "idle clock jumps to event");
    try {
        idle.Schedule(1, [](Clock&) {});
        throw std::logic_error("past event was accepted");
    } catch (const std::invalid_argument&) {
    }
}

void TestVfp() {
    constexpr Memory no_bus{};
    State state{};
    state.r[15] = 0x2000;
    Check(StepVfp(state, no_bus, 0xee300a81) == StepResult::Unsupported && state.r[15] == 0x2000,
          "FPEXC disables VFP");
    state.fpexc = 1u << 30;
    const auto execute = [&](Word instruction) {
        const auto pc = state.r[15];
        Check(StepVfp(state, no_bus, instruction) == StepResult::Executed, "VFP instruction decoded");
        Check(state.r[15] == pc + 4, "VFP sequential instruction address");
    };
    state.r[1] = std::bit_cast<Word>(1.0f);
    execute(0xee001a90); // VMOV s1, r1
    state.s[2] = std::bit_cast<Word>(3.0f);
    execute(0xee300a81); // VADD.F32 s0, s1, s2
    Check(state.s[0] == std::bit_cast<Word>(4.0f), "single-precision addition");
    Check(std::fesetround(FE_DOWNWARD) == 0, "host permits setting its rounding mode");
    execute(0xee800a81); // VDIV.F32 s0, s1, s2
    Check(state.s[0] == 0x3eaaaaab && (state.fpscr & 0x10) != 0,
          "VFP rounds to nearest and accumulates inexact");
    Check(std::fegetround() == FE_DOWNWARD, "guest floating point restores host rounding");
    std::fesetround(FE_TONEAREST);

    state.s[3] = std::bit_cast<Word>(3.0f);
    state.s[4] = state.s[3];
    execute(0xeef41a42); // VCMP.F32 s3, s4
    execute(0xeef1fa10); // VMRS APSR_nzcv, FPSCR
    Check((state.cpsr & 0xf0000000) == 0x60000000, "VCMP equal flags transfer into CPSR");
    execute(0x1e300a81); // VADDNE.F32 s0, s1, s2
    Check(state.s[0] == 0x3eaaaaab, "failed condition suppresses arithmetic");

    state.r[2] = 0x00000000;
    state.r[3] = 0x40080000;
    execute(0xec432b15); // VMOV d5, r2, r3
    state.r[2] = state.r[3] = 0;
    execute(0xec532b15); // VMOV r2, r3, d5
    Check(state.s[10] == 0 && state.s[11] == 0x40080000 && state.r[3] == 0x40080000,
          "double register and ARM pair share bytes");

    std::array<Word, 8> words{};
    words[3] = 0x477abc12;
    state.r[3] = 0;
    const Memory bus{&words, [](void* ctx, Word address, unsigned size, Word& value) {
        auto& ram = *static_cast<std::array<Word, 8>*>(ctx);
        if (size != 4 || address / 4 >= ram.size()) {
            return false;
        }
        value = ram[address / 4];
        return true;
    }, [](void* ctx, Word address, unsigned size, Word value) {
        auto& ram = *static_cast<std::array<Word, 8>*>(ctx);
        if (size != 4 || address / 4 >= ram.size()) return false;
        ram[address / 4] = value;
        return true;
    }};
    Check(StepVfp(state, bus, 0xed931a03) == StepResult::Executed && state.s[2] == words[3],
          "VFP load uses guest bus and scaled address");
    const auto pc = state.r[15];
    state.r[3] = 32;
    Check(StepVfp(state, bus, 0xed931a03) == StepResult::MemoryFault && state.r[15] == pc,
          "VFP load fault does not advance PC");

    state.r[0] = 4;
    state.s[6] = 0x11223344;
    state.s[7] = 0x55667788;
    state.s[8] = 0xaabbccdd;
    Check(StepVfp(state, bus, 0xec803a03) == StepResult::Executed &&
          words[1] == state.s[6] && words[2] == state.s[7] && words[3] == state.s[8] && state.r[0] == 4,
          "VSTMIA copies contiguous VFP words without writeback");
    state.r[13] = 8;
    Check(StepVfp(state, bus, 0xecbd8b02) == StepResult::Executed &&
          state.r[13] == 16 && state.s[16] == words[2] && state.s[17] == words[3],
          "VPOP loads the two words per D register and advances SP");
    state.r[13] = 28;
    Check(StepVfp(state, bus, 0xecbd8b02) == StepResult::MemoryFault &&
          state.r[13] == 28 && state.s[16] == words[2] && state.s[17] == words[3],
          "VPOP leaves registers and SP unchanged on an incomplete read");
}

void TestExceptionsAndFetch() {
    Cpu cpu;
    cpu.state.r[8] = 0x111;
    cpu.state.r[13] = 0x1000;
    cpu.banks.fiq_high[0] = 0x222;
    cpu.banks.sp_lr[1][0] = 0x2000;
    cpu.state.r[15] = 0x80;
    cpu.state.cpsr = 0x30;
    cpu.irq = cpu.fiq = true;
    cpu.exception_control = {true, true};
    Check(cpu.Step({}) == Cpu::Result::Exception, "FIQ has priority over pending IRQ");
    Check(cpu.state.r[15] == 0xffff001c && cpu.state.r[14] == 0x84 &&
          cpu.state.r[13] == 0x2000 && cpu.state.r[8] == 0x222 &&
          (cpu.state.cpsr & 0x3ff) == 0x3d1,
          "FIQ entry uses vector, masks, ARM state and banked registers");
    Check(ReturnFromException(cpu.state, cpu.banks, cpu.state.r[14] - 4) &&
          cpu.state.cpsr == 0x30 && cpu.state.r[15] == 0x80 &&
          cpu.state.r[13] == 0x1000 && cpu.state.r[8] == 0x111,
          "exception return restores Thumb state and user bank");

    cpu.irq = cpu.fiq = false;
    cpu.exception_control = {};
    const Memory bus{nullptr, [](void*, Word address, unsigned size, Word& value) {
        if (size != 2) {
            return false;
        }
        if (address == 0x80) {
            value = 0x2007; // MOVS r0, #7
            return true;
        }
        if (address == 0x82) {
            value = 0xdf00; // SVC #0
            return true;
        }
        return false;
    }};
    Check(cpu.Step(bus) == Cpu::Result::Instruction && cpu.state.r[0] == 7 &&
          cpu.state.r[15] == 0x82, "CPU fetches and interprets Thumb instructions");
    Check(cpu.Step(bus) == Cpu::Result::Exception && cpu.state.r[15] == 0x08 &&
          cpu.state.r[14] == 0x84 && (cpu.state.cpsr & 0x1f) == 0x13,
          "Thumb SVC saves the following instruction address");
    Check(ReturnFromException(cpu.state, cpu.banks, cpu.state.r[14]), "SVC return succeeds");
    Check(cpu.Step(bus) == Cpu::Result::Exception && cpu.state.r[15] == 0x0c &&
          cpu.state.r[14] == 0x88, "failed fetch enters the prefetch-abort vector");
}

void TestExclusives() {
    struct Shared {
        Reservations reservations{32};
        std::uint64_t data{0x1122334455667788ull};
    } shared;
    struct Port {
        Shared& shared;
        std::size_t core;
    } port0{shared, 0}, port1{shared, 1};
    const auto connect = [](Port& port) {
        return ExclusiveAccess{&port, [](void* ctx, Word address, unsigned bytes, std::uint64_t& value) {
            auto& port = *static_cast<Port*>(ctx);
            if (address != 0x100) {
                return false;
            }
            value = port.shared.data;
            port.shared.reservations.Mark(port.core, address, bytes);
            return true;
        }, [](void* ctx, Word address, unsigned bytes, std::uint64_t value) {
            auto& port = *static_cast<Port*>(ctx);
            if (address != 0x100) {
                return StoreExclusive::Fault;
            }
            if (!port.shared.reservations.Consume(port.core, address, bytes)) {
                return StoreExclusive::LostReservation;
            }
            port.shared.data = value;
            port.shared.reservations.Invalidate(address, bytes);
            return StoreExclusive::Stored;
        }, [](void* ctx) {
            auto& port = *static_cast<Port*>(ctx);
            port.shared.reservations.Clear(port.core);
        }};
    };
    State first{}, second{};
    first.r[0] = second.r[0] = 0x100;
    const auto op = [](State& state, const ExclusiveAccess& bus, Word inst) {
        Check(StepExclusive(state, bus, inst) == StepResult::Executed, "exclusive opcode decoded");
    };
    const auto bus0 = connect(port0);
    const auto bus1 = connect(port1);
    op(first, bus0, 0xe1b02f9f); // LDREXD r2/r3, [r0]
    op(second, bus1, 0xe1b02f9f);
    Check(first.r[2] == 0x55667788 && first.r[3] == 0x11223344, "doubleword reservation loaded");
    second.r[2] = 0xaabbccdd;
    op(second, bus1, 0xe1a01f92); // STREXD r1, r2/r3, [r0]
    Check(second.r[1] == 0 && shared.data == 0x11223344aabbccddull,
          "one core atomically consumes its reservation");
    op(first, bus0, 0xe1a01f92);
    Check(first.r[1] == 1 && shared.data == 0x11223344aabbccddull,
          "shared store invalidates the competing core reservation");
    op(first, bus0, 0xe1901f9f); // LDREX r1, [r0]
    op(first, bus0, 0xf57ff01f); // CLREX
    op(first, bus0, 0xe1801f92); // STREX r1, r2, [r0]
    Check(first.r[1] == 1, "CLREX preserves memory and forces exclusive store failure");
}

} // namespace

int main() {
    try {
        TestClock();
        TestVfp();
        TestExceptionsAndFetch();
        TestExclusives();
        std::cout << "ARM11 event clock, VFP, exception and exclusive tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
