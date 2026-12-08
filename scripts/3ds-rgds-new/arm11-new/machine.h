#pragma once

#include "exceptions.h"
#include "exclusive.h"

namespace RgdsArm11 {

class Cpu {
public:
    enum class Result { Instruction, Exception, Unsupported };

    State state{};
    BankedRegisters banks{};
    ExceptionControl exception_control{};
    ExclusiveAccess exclusive{};
    bool irq{};
    bool fiq{};

    // The bus owns address translation, page and device permissions. An
    // unsupported opcode leaves the CPU ready for examination at that PC.
    Result Step(const Memory& bus);
};

} // namespace RgdsArm11
