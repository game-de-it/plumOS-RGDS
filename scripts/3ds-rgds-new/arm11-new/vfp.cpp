#include "cpu.h"

#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>

namespace RgdsArm11 {
namespace {

constexpr auto Done = StepResult::Executed;
constexpr auto OutsideSubset = StepResult::Unsupported;
constexpr auto Fault = StepResult::MemoryFault;
constexpr std::uint32_t ConditionFlags = 0xf0000000;
constexpr std::uint32_t FpExceptions = 0x9f;
constexpr std::uint32_t FpEnabled = 1u << 30;
constexpr auto SupportedFpscr = ConditionFlags | FpExceptions;

bool ConditionPasses(std::uint32_t cpsr, unsigned condition) {
    const bool n = (cpsr >> 31) != 0;
    const bool z = (cpsr & (1u << 30)) != 0;
    const bool c = (cpsr & (1u << 29)) != 0;
    const bool v = (cpsr & (1u << 28)) != 0;
    const bool test[] = {z, c, n, v, c && !z, n == v, !z && n == v, true};
    return test[condition >> 1] != static_cast<bool>(condition & 1);
}

unsigned SingleOrDouble(unsigned low_bits, unsigned high_bit, bool dbl) {
    return dbl ? (low_bits | (high_bit << 4)) * 2 : (low_bits << 1) | high_bit;
}

std::uint64_t GetBits(const State& state, unsigned index, bool dbl) {
    std::uint64_t value = state.s[index];
    if (dbl) {
        value |= static_cast<std::uint64_t>(state.s[index + 1]) << 32;
    }
    return value;
}

void SetBits(State& state, unsigned index, bool dbl, std::uint64_t bits) {
    state.s[index] = static_cast<std::uint32_t>(bits);
    if (dbl) {
        state.s[index + 1] = static_cast<std::uint32_t>(bits >> 32);
    }
}

StepResult Finish(State& state) {
    state.r[15] += 4;
    return Done;
}

struct FpEnvironment {
    std::fenv_t original{};
    bool saved = std::feholdexcept(&original) == 0;

    ~FpEnvironment() {
        if (saved) {
            std::fesetenv(&original);
        }
    }
};

enum class FpOp { Add, Subtract, Multiply, Divide, SquareRoot, Compare };

template<class Bits>
bool IsUnmodelledInput(Bits bits) {
    constexpr unsigned mantissa_bits = sizeof(Bits) == 8 ? 52 : 23;
    constexpr Bits mantissa = (Bits{1} << mantissa_bits) - 1;
    constexpr Bits exponent = sizeof(Bits) == 8 ? 0x7ff : 0xff;
    const Bits field = (bits >> mantissa_bits) & exponent;
    return (bits & mantissa) != 0 && (field == 0 || field == exponent);
}

template<class Float, class Bits>
StepResult Scalar(State& state, unsigned dest, unsigned left, unsigned right, FpOp op,
                  bool compare_zero = false) {
    constexpr bool dbl = sizeof(Float) == 8;
    const auto left_bits = static_cast<Bits>(GetBits(state, left, dbl));
    const auto right_bits = compare_zero ? Bits{} : static_cast<Bits>(GetBits(state, right, dbl));
    if ((state.fpscr & ~SupportedFpscr) != 0 || IsUnmodelledInput(left_bits) ||
        IsUnmodelledInput(right_bits)) {
        return OutsideSubset;
    }
    const auto a = std::bit_cast<Float>(left_bits);
    const auto b = std::bit_cast<Float>(right_bits);

    if (op == FpOp::Compare) {
        const std::uint32_t flags = a == b ? 0x60000000 : a < b ? 0x80000000 : 0x20000000;
        state.fpscr = (state.fpscr & ~ConditionFlags) | flags;
        return Finish(state);
    }

    FpEnvironment fp;
    if (!fp.saved || std::fesetround(FE_TONEAREST) != 0) {
        return OutsideSubset;
    }
    // Materialize the host result before reading its floating-point status.
    volatile Float rounded{};
    switch (op) {
    case FpOp::Add: rounded = a + b; break;
    case FpOp::Subtract: rounded = a - b; break;
    case FpOp::Multiply: rounded = a * b; break;
    case FpOp::Divide: rounded = a / b; break;
    case FpOp::SquareRoot: rounded = std::sqrt(b); break;
    case FpOp::Compare: return OutsideSubset;
    }
    const Float result = rounded;
    const int exceptions = std::fetestexcept(FE_ALL_EXCEPT);
    if ((exceptions & (FE_INVALID | FE_UNDERFLOW)) || std::isnan(result) ||
        std::fpclassify(result) == FP_SUBNORMAL) {
        return OutsideSubset;
    }
    if (exceptions & FE_DIVBYZERO) {
        state.fpscr |= 1u << 1;
    }
    if (exceptions & FE_OVERFLOW) {
        state.fpscr |= 1u << 2;
    }
    if (exceptions & FE_INEXACT) {
        state.fpscr |= 1u << 4;
    }
    SetBits(state, dest, dbl, std::bit_cast<Bits>(result));
    return Finish(state);
}

StepResult TransferWordPair(State& state, std::uint32_t instruction) {
    const unsigned rt = (instruction >> 12) & 15;
    const unsigned rt2 = (instruction >> 16) & 15;
    const unsigned index = (instruction & 15) * 2;
    if (rt == 15 || rt2 == 15 || (instruction & 0x20) != 0) {
        return OutsideSubset;
    }
    if (instruction & (1u << 20)) {
        if (rt == rt2) {
            return OutsideSubset;
        }
        state.r[rt] = state.s[index];
        state.r[rt2] = state.s[index + 1];
    } else {
        state.s[index] = state.r[rt];
        state.s[index + 1] = state.r[rt2];
    }
    return Finish(state);
}

StepResult LoadStore(State& state, const Memory& bus, std::uint32_t instruction,
                     unsigned index, bool dbl) {
    const bool load = (instruction & (1u << 20)) != 0;
    const unsigned rn = (instruction >> 16) & 15;
    if ((!load && rn == 15) || (state.cpsr & (1u << 9))) {
        return OutsideSubset;
    }
    const auto base = rn == 15 ? (state.r[15] + 8) & ~3u : state.r[rn];
    const auto offset = (instruction & 255) * 4;
    auto address = (instruction & (1u << 23)) ? base + offset : base - offset;
    if (address & 3) {
        return OutsideSubset;
    }
    const auto words = dbl ? 2u : 1u;
    if (load) {
        std::uint32_t value[2]{};
        for (unsigned i = 0; i < words; ++i, address += 4) {
            if (!bus.read || !bus.read(bus.context, address, 4, value[i])) {
                return Fault;
            }
        }
        for (unsigned i = 0; i < words; ++i) {
            state.s[index + i] = value[i];
        }
    } else {
        for (unsigned i = 0; i < words; ++i, address += 4) {
            if (!bus.write || !bus.write(bus.context, address, 4, state.s[index + i])) {
                return Fault;
            }
        }
    }
    return Finish(state);
}

StepResult LoadStoreMultiple(State& state, const Memory& bus, std::uint32_t instruction,
                             unsigned first_register, bool dbl) {
    const bool before = instruction & (1u << 24);
    const bool increment = instruction & (1u << 23);
    const bool writeback = instruction & (1u << 21);
    const bool load = instruction & (1u << 20);
    const auto base_register = (instruction >> 16) & 15;
    const auto words = instruction & 255u;
    // VFPv2 supplies increment-after and writeback decrement-before.
    if ((before ? increment || !writeback : !increment) || base_register == 15 ||
        words == 0 || first_register + words > 32 || (dbl && (words & 1)) ||
        (state.cpsr & (1u << 9))) return OutsideSubset;
    const auto base = state.r[base_register];
    const auto bytes = words * 4;
    if ((base & 3) || (increment ? base > UINT32_MAX - bytes : base < bytes)) {
        return OutsideSubset;
    }
    auto address = increment ? base : base - bytes;
    if (load) {
        std::array<std::uint32_t, 32> values{};
        for (unsigned i = 0; i < words; ++i, address += 4) {
            if (!bus.read || !bus.read(bus.context, address, 4, values[i])) return Fault;
        }
        for (unsigned i = 0; i < words; ++i) state.s[first_register + i] = values[i];
    } else {
        for (unsigned i = 0; i < words; ++i, address += 4) {
            if (!bus.write || !bus.write(bus.context, address, 4, state.s[first_register + i])) return Fault;
        }
    }
    if (writeback) state.r[base_register] = increment ? base + bytes : base - bytes;
    return Finish(state);
}

} // namespace

StepResult StepVfp(State& state, const Memory& bus, std::uint32_t instruction) {
    const unsigned cond = instruction >> 28;
    if (cond == 15 || (state.cpsr & 0x20) != 0 || (state.fpexc & FpEnabled) == 0 ||
        (instruction & 0x00000e00) != 0x00000a00 ||
        (instruction & 0x0c000000) != 0x0c000000) {
        return OutsideSubset;
    }
    if (!ConditionPasses(state.cpsr, cond)) {
        return Finish(state);
    }

    const auto rt = (instruction >> 12) & 15;
    switch (instruction & 0x0fff0fff) {
    case 0x0ef10a10:
        if (rt == 15) {
            state.cpsr = (state.cpsr & ~ConditionFlags) | (state.fpscr & ConditionFlags);
        } else {
            state.r[rt] = state.fpscr;
        }
        return Finish(state);
    case 0x0ee10a10:
        if (rt == 15 || (state.r[rt] & ~SupportedFpscr) != 0) {
            return OutsideSubset;
        }
        state.fpscr = state.r[rt];
        return Finish(state);
    }
    if ((instruction & 0x0fe00f7f) == 0x0e000a10) {
        if (rt == 15) {
            return OutsideSubset;
        }
        const unsigned index = ((instruction >> 15) & 30) | ((instruction >> 7) & 1);
        if (instruction & (1u << 20)) {
            state.r[rt] = state.s[index];
        } else {
            state.s[index] = state.r[rt];
        }
        return Finish(state);
    }
    if ((instruction & 0x0fe00fd0) == 0x0c400b10) {
        return TransferWordPair(state, instruction);
    }

    const bool dbl = (instruction & (1u << 8)) != 0;
    const auto dest = SingleOrDouble(rt, (instruction >> 22) & 1, dbl);
    if (dest >= 32) {
        return OutsideSubset;
    }
    if ((instruction & 0x0f200e00) == 0x0d000a00) {
        return LoadStore(state, bus, instruction, dest, dbl);
    }
    if ((instruction & 0x0e000e00) == 0x0c000a00) {
        return LoadStoreMultiple(state, bus, instruction, dest, dbl);
    }
    const auto right = SingleOrDouble(instruction & 15, (instruction >> 5) & 1, dbl);
    if (right >= 32) {
        return OutsideSubset;
    }
    auto scalar = [&](FpOp op, unsigned left, bool compare_zero = false) {
        if (left >= 32) {
            return OutsideSubset;
        }
        return dbl ? Scalar<double, std::uint64_t>(state, dest, left, right, op, compare_zero)
                   : Scalar<float, std::uint32_t>(state, dest, left, right, op, compare_zero);
    };
    const auto sign = std::uint64_t{1} << (dbl ? 63 : 31);
    switch (instruction & 0x0fbf0ed0) {
    case 0x0eb00a40: SetBits(state, dest, dbl, GetBits(state, right, dbl)); return Finish(state);
    case 0x0eb00ac0: SetBits(state, dest, dbl, GetBits(state, right, dbl) & ~sign); return Finish(state);
    case 0x0eb10a40: SetBits(state, dest, dbl, GetBits(state, right, dbl) ^ sign); return Finish(state);
    case 0x0eb10ac0: return scalar(FpOp::SquareRoot, right);
    case 0x0eb40a40:
    case 0x0eb40ac0: return scalar(FpOp::Compare, dest);
    case 0x0eb50a40:
    case 0x0eb50ac0: return right == 0 ? scalar(FpOp::Compare, dest, true) : OutsideSubset;
    }

    const auto left = SingleOrDouble((instruction >> 16) & 15, (instruction >> 7) & 1, dbl);
    switch (instruction & 0x0fb00e50) {
    case 0x0e300a00: return scalar(FpOp::Add, left);
    case 0x0e300a40: return scalar(FpOp::Subtract, left);
    case 0x0e200a00: return scalar(FpOp::Multiply, left);
    case 0x0e800a00: return scalar(FpOp::Divide, left);
    default: return OutsideSubset;
    }
}

} // namespace RgdsArm11
