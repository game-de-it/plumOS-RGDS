#pragma once

#include <cstdint>
#include <optional>

namespace RgdsArm11::Detail {

enum class VfpOp {
    ReadStatus, ReadWord, WriteWord, ReadPair, WritePair,
    Move, Abs, Neg, Sqrt, Compare, CompareZero,
    Add, Subtract, Multiply, Divide, MultiplyNeg,
    MultiplyAdd, MultiplySub, NegMultiplyAdd, NegMultiplySub,
};

struct VfpInstruction {
    VfpOp op;
    unsigned condition;
    unsigned rd{};
    unsigned rn{};
    unsigned rm{};
    bool dbl{};
    bool signal_quiet_nan{};
};

// Floating-point registers are indexed as words in the ARM11 register bank.
constexpr unsigned FpIndex(unsigned reg, unsigned high, bool dbl) {
    return dbl ? 2 * (reg | (high << 4)) : 2 * reg + high;
}

inline std::optional<VfpInstruction> DecodeVfp(std::uint32_t word) {
    const auto cond = word >> 28;
    if (cond == 15 || (word & 0x0c000e00) != 0x0c000a00) return {};

    const auto t = (word >> 12) & 15;
    const auto n = (word >> 16) & 15;
    const auto m = word & 15;
    const bool to_arm = word & (1u << 20);
    if ((word & 0x0fff0fff) == 0x0ef10a10) {
        return VfpInstruction{VfpOp::ReadStatus, cond, t};
    }
    if ((word & 0x0fe00f7f) == 0x0e000a10 && t != 15) {
        return VfpInstruction{to_arm ? VfpOp::ReadWord : VfpOp::WriteWord, cond, t,
                              FpIndex(n, (word >> 7) & 1, false)};
    }
    if ((word & 0x0fe00fd0) == 0x0c400b10 && t != 15 && n != 15 &&
        (word & 0x20) == 0 && (!to_arm || t != n)) {
        return VfpInstruction{to_arm ? VfpOp::ReadPair : VfpOp::WritePair, cond, t, n, 2 * m};
    }

    const bool dbl = word & (1u << 8);
    const auto dst = FpIndex(t, (word >> 22) & 1, dbl);
    const auto lhs = FpIndex(n, (word >> 7) & 1, dbl);
    const auto rhs = FpIndex(m, (word >> 5) & 1, dbl);
    if (dst >= 32 || rhs >= 32) return {};

    switch (word & 0x0fbf0ed0) {
    case 0x0eb00a40: return VfpInstruction{VfpOp::Move, cond, dst, 0, rhs, dbl};
    case 0x0eb00ac0: return VfpInstruction{VfpOp::Abs, cond, dst, 0, rhs, dbl};
    case 0x0eb10a40: return VfpInstruction{VfpOp::Neg, cond, dst, 0, rhs, dbl};
    case 0x0eb10ac0: return VfpInstruction{VfpOp::Sqrt, cond, dst, 0, rhs, dbl};
    case 0x0eb40a40: return VfpInstruction{VfpOp::Compare, cond, 0, dst, rhs, dbl};
    case 0x0eb40ac0: return VfpInstruction{VfpOp::Compare, cond, 0, dst, rhs, dbl, true};
    case 0x0eb50a40:
    case 0x0eb50ac0:
        if (rhs == 0) {
            return VfpInstruction{VfpOp::CompareZero, cond, 0, dst, 0, dbl, bool(word & 0x80)};
        }
        return {};
    }

    if (lhs >= 32) return {};
    VfpOp operation;
    switch (word & 0x0fb00e50) {
    case 0x0e000a00: operation = VfpOp::MultiplyAdd; break;
    case 0x0e000a40: operation = VfpOp::MultiplySub; break;
    case 0x0e100a00: operation = VfpOp::NegMultiplySub; break;
    case 0x0e100a40: operation = VfpOp::NegMultiplyAdd; break;
    case 0x0e200a00: operation = VfpOp::Multiply; break;
    case 0x0e200a40: operation = VfpOp::MultiplyNeg; break;
    case 0x0e300a00: operation = VfpOp::Add; break;
    case 0x0e300a40: operation = VfpOp::Subtract; break;
    case 0x0e800a00: operation = VfpOp::Divide; break;
    default: return {};
    }
    return VfpInstruction{operation, cond, dst, lhs, rhs, dbl};
}

} // namespace RgdsArm11::Detail
