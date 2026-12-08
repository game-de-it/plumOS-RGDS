#include "machine.h"

namespace RgdsArm11 {

Cpu::Result Cpu::Step(const Memory& bus) {
    if ((fiq && EnterException(state, banks, Exception::Fiq, exception_control)) ||
        (irq && EnterException(state, banks, Exception::Irq, exception_control))) {
        return Result::Exception;
    }

    const bool thumb = (state.cpsr & 0x20) != 0;
    const auto pc = state.r[15];
    const unsigned width = thumb ? 2 : 4;
    std::uint32_t instruction{};
    if ((pc & (width - 1)) || !bus.read || !bus.read(bus.context, pc, width, instruction)) {
        return EnterException(state, banks, Exception::PrefetchAbort, exception_control)
            ? Result::Exception : Result::Unsupported;
    }

    auto step = thumb ? StepThumb(state, bus, static_cast<std::uint16_t>(instruction))
                      : StepArm(state, bus, instruction);
    if (!thumb && step == StepResult::Unsupported) {
        step = StepVfp(state, bus, instruction);
    }
    if (!thumb && step == StepResult::Unsupported) {
        step = StepExclusive(state, exclusive, instruction);
    }

    switch (step) {
    case StepResult::Executed: return Result::Instruction;
    case StepResult::Supervisor:
        return EnterException(state, banks, Exception::Supervisor, exception_control)
            ? Result::Exception : Result::Unsupported;
    case StepResult::MemoryFault:
        return EnterException(state, banks, Exception::DataAbort, exception_control)
            ? Result::Exception : Result::Unsupported;
    case StepResult::Unsupported: return Result::Unsupported;
    }
    return Result::Unsupported;
}

} // namespace RgdsArm11
