#pragma once

#include "cpu.h"

#include <array>

namespace RgdsArm11 {

enum class Exception { Undefined, Supervisor, PrefetchAbort, DataAbort, Irq, Fiq };

// User and System share slot 0. FIQ has an additional bank for r8-r12.
struct BankedRegisters {
    std::array<std::array<std::uint32_t, 2>, 6> sp_lr{};
    std::array<std::uint32_t, 5> user_high{}, fiq_high{};
    std::array<std::uint32_t, 6> spsr{};
};

struct ExceptionControl {
    bool high_vectors{};
    bool big_endian_on_entry{};
};

// For IRQ/FIQ PC denotes the next unexecuted instruction. For synchronous
// exceptions PC denotes the instruction that raised the exception.
bool EnterException(State&, BankedRegisters&, Exception, ExceptionControl = {});
bool ReturnFromException(State&, BankedRegisters&, std::uint32_t resume_address);

} // namespace RgdsArm11
