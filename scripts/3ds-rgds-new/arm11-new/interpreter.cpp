#include "cpu.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

namespace RgdsArm11 {
namespace {

using Word = std::uint32_t;

constexpr Word Negative = 1u << 31;
constexpr Word Zero = 1u << 30;
constexpr Word Carry = 1u << 29;
constexpr Word Overflow = 1u << 28;
constexpr Word Saturation = 1u << 27;
constexpr Word GreaterEqual = 0x000f0000u;
constexpr Word Jazelle = 1u << 24;
constexpr Word Thumb = 1u << 5;
constexpr Word AlternateEndian = 1u << 9;
constexpr Word ModeMask = 0x1fu;
constexpr Word UserMode = 0x10u;
constexpr unsigned Stack = 13;
constexpr unsigned Link = 14;
constexpr unsigned Pc = 15;

constexpr Word Bits(Word value, unsigned lsb, unsigned width) {
    return (value >> lsb) & ((1u << width) - 1u);
}

constexpr bool Bit(Word value, unsigned index) {
    return ((value >> index) & 1u) != 0;
}

constexpr Word SignExtend(Word value, unsigned width) {
    const Word sign = Word{1} << (width - 1);
    return (Bits(value, 0, width) ^ sign) - sign;
}

constexpr bool Condition(Word cpsr, unsigned condition) {
    const bool n = (cpsr & Negative) != 0;
    const bool z = (cpsr & Zero) != 0;
    const bool c = (cpsr & Carry) != 0;
    const bool v = (cpsr & Overflow) != 0;
    bool result = false;
    switch (condition >> 1) {
    case 0: result = z; break;
    case 1: result = c; break;
    case 2: result = n; break;
    case 3: result = v; break;
    case 4: result = c && !z; break;
    case 5: result = n == v; break;
    case 6: result = !z && n == v; break;
    case 7: return condition == 14;
    }
    return result != ((condition & 1u) != 0);
}

constexpr Word ReadReg(const State& state, unsigned reg, Word pc_offset) {
    return state.r[reg] + (reg == Pc ? pc_offset : 0u);
}

StepResult Next(State& state, Word bytes) {
    state.r[Pc] += bytes;
    return StepResult::Executed;
}

void BranchExchange(State& state, Word target) {
    const bool thumb = (target & 1u) != 0;
    state.cpsr = (state.cpsr & ~Thumb) | (thumb ? Thumb : 0);
    state.r[Pc] = target & ~(thumb ? 1u : 3u);
}

struct ShiftResult {
    Word value;
    bool carry;
};

ShiftResult Shift(Word value, unsigned kind, unsigned count, bool input_carry, bool immediate) {
    if (count == 0) {
        if (!immediate || kind == 0) {
            return {value, input_carry};
        }
        if (kind == 3) {
            return {(value >> 1) | (input_carry ? Negative : 0), Bit(value, 0)};
        }
        count = 32;
    }

    switch (kind) {
    case 0:
        return {count < 32 ? value << count : 0, count <= 32 && Bit(value, 32 - count)};
    case 1:
        return {count < 32 ? value >> count : 0, count <= 32 && Bit(value, count - 1)};
    case 2:
        if (count >= 32) {
            return {Bit(value, 31) ? ~Word{0} : 0, Bit(value, 31)};
        }
        return {std::bit_cast<Word>(std::bit_cast<std::int32_t>(value) >> count),
                Bit(value, count - 1)};
    default: {
        const Word result = std::rotr(value, static_cast<int>(count & 31));
        return {result, Bit(result, 31)};
    }
    }
}

struct Arithmetic {
    Word value;
    bool carry;
    bool overflow;
};

Arithmetic Add(Word lhs, Word rhs, bool carry) {
    const std::uint64_t sum = std::uint64_t{lhs} + rhs + carry;
    const Word result = static_cast<Word>(sum);
    const bool overflow = (~(lhs ^ rhs) & (lhs ^ result) & Negative) != 0;
    return {result, sum >> 32 != 0, overflow};
}

Word Nz(Word value) {
    return (value & Negative) | (value == 0 ? Zero : 0);
}

void SetNz(State& state, Word value) {
    state.cpsr = (state.cpsr & ~(Negative | Zero)) | Nz(value);
}

void SetNzc(State& state, ShiftResult result) {
    state.cpsr = (state.cpsr & ~Carry) | (result.carry ? Carry : 0);
    SetNz(state, result.value);
}

void SetNzcv(State& state, Arithmetic result) {
    state.cpsr = (state.cpsr & ~(Negative | Zero | Carry | Overflow)) | Nz(result.value) |
                 (result.carry ? Carry : 0) | (result.overflow ? Overflow : 0);
}

struct Transfer {
    Word address;
    unsigned reg;
    unsigned size;
    bool load;
    bool sign = false;
};

StepResult SingleTransfer(State& state, const Memory& memory, Transfer transfer, Word bytes) {
    if ((state.cpsr & AlternateEndian) || (transfer.address & (transfer.size - 1u)) ||
        (transfer.reg == Pc && (!transfer.load || transfer.size != 4))) {
        return StepResult::Unsupported;
    }
    if (transfer.load) {
        Word value = 0;
        if (!memory.read || !memory.read(memory.context, transfer.address, transfer.size, value)) {
            return StepResult::MemoryFault;
        }
        if (transfer.size != 4) {
            const auto width = transfer.size * 8;
            value = transfer.sign ? SignExtend(value, width) : Bits(value, 0, width);
        }
        if (transfer.reg == Pc) {
            BranchExchange(state, value);
            return StepResult::Executed;
        }
        state.r[transfer.reg] = value;
    } else {
        const Word value = state.r[transfer.reg];
        const Word data = transfer.size == 4 ? value : Bits(value, 0, transfer.size * 8);
        if (!memory.write || !memory.write(memory.context, transfer.address, transfer.size, data)) {
            return StepResult::MemoryFault;
        }
    }
    return Next(state, bytes);
}

StepResult PairTransfer(State& state, const Memory& memory, Word address, unsigned reg, bool load) {
    if ((state.cpsr & AlternateEndian) || (address & 7u) || (reg & 1u) || reg >= Link) {
        return StepResult::Unsupported;
    }
    if (load) {
        Word lo = 0;
        Word hi = 0;
        if (!memory.read || !memory.read(memory.context, address, 4, lo) ||
            !memory.read(memory.context, address + 4u, 4, hi)) {
            return StepResult::MemoryFault;
        }
        state.r[reg] = lo;
        state.r[reg + 1] = hi;
    } else if (!memory.write || !memory.write(memory.context, address, 4, state.r[reg]) ||
               !memory.write(memory.context, address + 4u, 4, state.r[reg + 1])) {
        return StepResult::MemoryFault;
    }
    return Next(state, 4);
}

StepResult MultipleTransfer(State& state, const Memory& memory, unsigned base, Word registers,
                            bool load, bool writeback, bool increment, bool before, Word bytes) {
    const Word address_base = state.r[base];
    if ((state.cpsr & AlternateEndian) || (address_base & 3u) || registers == 0 || base == Pc ||
        (!load && Bit(registers, Pc))) {
        return StepResult::Unsupported;
    }
    const auto size = static_cast<Word>(std::popcount(registers)) * 4u;
    Word address = increment ? address_base + (before ? 4u : 0u)
                             : address_base - size + (before ? 0u : 4u);
    std::array<Word, 16> loaded{};
    for (unsigned reg = 0; reg < 16; ++reg) {
        if (!Bit(registers, reg)) {
            continue;
        }
        if (load) {
            if (!memory.read || !memory.read(memory.context, address, 4, loaded[reg])) {
                return StepResult::MemoryFault;
            }
        } else if (!memory.write || !memory.write(memory.context, address, 4, state.r[reg])) {
            // A guest fault can follow an earlier committed store in the same transfer.
            return StepResult::MemoryFault;
        }
        address += 4;
    }
    if (writeback) {
        state.r[base] = increment ? address_base + size : address_base - size;
    }
    if (load) {
        for (unsigned reg = 0; reg < Pc; ++reg) {
            if (Bit(registers, reg)) {
                state.r[reg] = loaded[reg];
            }
        }
        if (Bit(registers, Pc)) {
            BranchExchange(state, loaded[Pc]);
            return StepResult::Executed;
        }
    }
    return Next(state, bytes);
}

StepResult ArmDataProcessing(State& state, Word instruction) {
    const unsigned op = Bits(instruction, 21, 4);
    const bool flags = Bit(instruction, 20);
    const unsigned rn = Bits(instruction, 16, 4);
    const unsigned rd = Bits(instruction, 12, 4);
    const bool test = op >= 8 && op <= 11;
    if ((test && (!flags || rd != 0)) || (!test && rd == Pc && flags)) {
        return StepResult::Unsupported;
    }
    const bool carry = (state.cpsr & Carry) != 0;
    ShiftResult rhs{};
    if (Bit(instruction, 25)) {
        const int count = static_cast<int>(Bits(instruction, 8, 4) * 2u);
        const Word operand = std::rotr(Bits(instruction, 0, 8), count);
        rhs = {operand, count != 0 ? Bit(operand, 31) : carry};
    } else {
        const auto rm = Bits(instruction, 0, 4);
        const auto kind = Bits(instruction, 5, 2);
        if (Bit(instruction, 4)) {
            const auto rs = Bits(instruction, 8, 4);
            if (Bit(instruction, 7) || rs == Pc || rm == Pc || rn == Pc || rd == Pc) {
                return StepResult::Unsupported;
            }
            rhs = Shift(state.r[rm], kind, state.r[rs] & 255u, carry, false);
        } else {
            rhs = Shift(ReadReg(state, rm, 8), kind, Bits(instruction, 7, 5), carry, true);
        }
    }
    const Word lhs = ReadReg(state, rn, 8);
    Word result = 0;
    Arithmetic math{};
    bool arithmetic = false;
    switch (op) {
    case 0: case 8: result = lhs & rhs.value; break;
    case 1: case 9: result = lhs ^ rhs.value; break;
    case 2: case 10: math = Add(lhs, ~rhs.value, true); arithmetic = true; break;
    case 3: math = Add(rhs.value, ~lhs, true); arithmetic = true; break;
    case 4: case 11: math = Add(lhs, rhs.value, false); arithmetic = true; break;
    case 5: math = Add(lhs, rhs.value, carry); arithmetic = true; break;
    case 6: math = Add(lhs, ~rhs.value, carry); arithmetic = true; break;
    case 7: math = Add(rhs.value, ~lhs, carry); arithmetic = true; break;
    case 12: result = lhs | rhs.value; break;
    case 13: result = rhs.value; break;
    case 14: result = lhs & ~rhs.value; break;
    case 15: result = ~rhs.value; break;
    }
    if (arithmetic) {
        result = math.value;
    }
    if (flags) {
        if (arithmetic) {
            SetNzcv(state, math);
        } else {
            SetNzc(state, {result, rhs.carry});
        }
    }
    if (!test) {
        if (rd == Pc) {
            state.r[Pc] = result & ~Word{3};
            return StepResult::Executed;
        }
        state.r[rd] = result;
    }
    return Next(state, 4);
}

StepResult ArmMultiply(State& state, Word instruction) {
    const auto rm = Bits(instruction, 0, 4);
    const auto rs = Bits(instruction, 8, 4);
    const auto lo = Bits(instruction, 12, 4);
    const auto hi = Bits(instruction, 16, 4);
    const bool set_flags = Bit(instruction, 20);
    const bool accumulate = Bit(instruction, 21);
    const bool wide = Bit(instruction, 23);
    if (rm == Pc || rs == Pc || lo == Pc || hi == Pc ||
        (wide ? lo == hi : (!accumulate && lo != 0))) {
        return StepResult::Unsupported;
    }
    if (wide) {
        std::uint64_t result = 0;
        if (Bit(instruction, 22)) {
            const auto a = std::int64_t{std::bit_cast<std::int32_t>(state.r[rm])};
            const auto b = std::int64_t{std::bit_cast<std::int32_t>(state.r[rs])};
            result = static_cast<std::uint64_t>(a * b);
        } else {
            result = std::uint64_t{state.r[rm]} * state.r[rs];
        }
        if (accumulate) {
            result += (std::uint64_t{state.r[hi]} << 32) | state.r[lo];
        }
        state.r[hi] = static_cast<Word>(result >> 32);
        state.r[lo] = static_cast<Word>(result);
        if (set_flags) {
            const Word flags = (state.r[hi] & Negative) | (result == 0 ? Zero : 0);
            state.cpsr = (state.cpsr & ~(Negative | Zero)) | flags;
        }
    } else {
        const Word result = state.r[rm] * state.r[rs] + (accumulate ? state.r[lo] : 0);
        state.r[hi] = result;
        if (set_flags) {
            SetNz(state, result);
        }
    }
    return Next(state, 4);
}

std::int64_t Signed(Word value) {
    return std::bit_cast<std::int32_t>(value);
}

std::int64_t SignedHalf(Word value, bool top) {
    return Signed(SignExtend(value >> (top ? 16 : 0), 16));
}

std::int64_t Clamp(std::int64_t value, unsigned width, bool is_unsigned) {
    const auto bound = std::int64_t{1} << (is_unsigned ? width : width - 1u);
    return std::clamp(value, is_unsigned ? std::int64_t{0} : -bound, bound - 1);
}

void SetQ(State& state, bool raised) {
    if (raised) {
        state.cpsr |= Saturation;
    }
}

void StoreSignedSum(State& state, unsigned rd, std::int64_t sum) {
    state.r[rd] = static_cast<Word>(sum);
    SetQ(state, Signed(state.r[rd]) != sum);
}

void AccumulateLong(State& state, unsigned lo, unsigned hi, std::int64_t value) {
    const auto old_accumulator = (std::uint64_t{state.r[hi]} << 32u) | state.r[lo];
    const auto result = old_accumulator + static_cast<std::uint64_t>(value);
    state.r[lo] = static_cast<Word>(result);
    state.r[hi] = static_cast<Word>(result >> 32u);
}

StepResult ArmDspMultiply(State& state, Word instruction) {
    const unsigned rd = Bits(instruction, 16, 4);
    const unsigned ra = Bits(instruction, 12, 4);
    const unsigned rs = Bits(instruction, 8, 4);
    const unsigned rm = Bits(instruction, 0, 4);
    const unsigned op = Bits(instruction, 21, 2);
    const bool x = Bit(instruction, 5);
    const bool y = Bit(instruction, 6);
    if (rd == Pc || ra == Pc || rs == Pc || rm == Pc || (op == 2 && rd == ra) ||
        (((op == 1 && x) || op == 3) && ra != 0)) {
        return StepResult::Unsupported;
    }
    const auto half_operand = SignedHalf(state.r[rs], y);
    if (op == 1) {
        const auto product = (Signed(state.r[rm]) * half_operand) >> 16;
        if (x) {
            state.r[rd] = static_cast<Word>(product);
        } else {
            StoreSignedSum(state, rd, product + Signed(state.r[ra]));
        }
    } else {
        const auto product = SignedHalf(state.r[rm], x) * half_operand;
        switch (op) {
        case 0: StoreSignedSum(state, rd, product + Signed(state.r[ra])); break;
        case 2: AccumulateLong(state, ra, rd, product); break;
        case 3: state.r[rd] = static_cast<Word>(product); break;
        }
    }
    return Next(state, 4);
}

StepResult ArmSaturatingAdd(State& state, Word instruction) {
    const unsigned rn = Bits(instruction, 16, 4);
    const unsigned rd = Bits(instruction, 12, 4);
    const unsigned rm = Bits(instruction, 0, 4);
    if (rn == Pc || rd == Pc || rm == Pc) {
        return StepResult::Unsupported;
    }
    auto rhs = Signed(state.r[rn]);
    if (Bit(instruction, 22)) {
        const auto doubled = rhs * 2;
        rhs = Clamp(doubled, 32, false);
        SetQ(state, rhs != doubled);
    }
    const auto raw = Signed(state.r[rm]) + (Bit(instruction, 21) ? -rhs : rhs);
    const auto result = Clamp(raw, 32, false);
    state.r[rd] = static_cast<Word>(result);
    SetQ(state, result != raw);
    return Next(state, 4);
}

StepResult ArmTransfer(State& state, const Memory& memory, Word instruction, bool extra) {
    const auto rn = Bits(instruction, 16, 4);
    const auto rd = Bits(instruction, 12, 4);
    const bool preindex = Bit(instruction, 24);
    const bool write = Bit(instruction, 21);
    const bool writeback = !preindex || write;
    if ((!preindex && write) || (writeback && (rn == Pc || rn == rd))) {
        return StepResult::Unsupported;
    }
    Word offset = 0;
    unsigned size = 0;
    bool sign = false;
    bool pair = false;
    bool pair_load = false;
    const bool load = Bit(instruction, 20);
    if (extra) {
        const unsigned operation = Bits(instruction, 5, 2);
        pair = operation != 1 && !load;
        pair_load = operation == 2;
        if (rd == Pc || (pair && writeback && rn == rd + 1u)) {
            return StepResult::Unsupported;
        }
        size = operation == 2 ? 1 : 2;
        sign = operation != 1;
        if (Bit(instruction, 22)) {
            offset = Bits(instruction, 0, 4) | (Bits(instruction, 8, 4) << 4);
        } else {
            const auto rm = Bits(instruction, 0, 4);
            if (rm == Pc || Bits(instruction, 8, 4) != 0 ||
                (pair && pair_load && (rm == rd || rm == rd + 1u))) {
                return StepResult::Unsupported;
            }
            offset = state.r[rm];
        }
    } else {
        size = Bit(instruction, 22) ? 1 : 4;
        if (Bit(instruction, 25)) {
            const auto rm = Bits(instruction, 0, 4);
            if (rm == Pc || Bit(instruction, 4)) {
                return StepResult::Unsupported;
            }
            offset = Shift(state.r[rm], Bits(instruction, 5, 2), Bits(instruction, 7, 5),
                           (state.cpsr & Carry) != 0, true).value;
        } else {
            offset = Bits(instruction, 0, 12);
        }
    }
    const Word base = ReadReg(state, rn, 8);
    const Word adjusted = Bit(instruction, 23) ? base + offset : base - offset;
    const Word address = preindex ? adjusted : base;
    const auto result = pair ? PairTransfer(state, memory, address, rd, pair_load)
                             : SingleTransfer(state, memory, {address, rd, size, load, sign}, 4);
    if (result == StepResult::Executed && writeback) {
        state.r[rn] = adjusted;
    }
    return result;
}

StepResult ArmWriteStatus(State& state, Word instruction) {
    const unsigned fields = Bits(instruction, 16, 4);
    const bool immediate = Bit(instruction, 25);
    const unsigned rm = Bits(instruction, 0, 4);
    const bool user = (state.cpsr & ModeMask) == UserMode;
    if (fields == 0 || (!immediate && rm == Pc) || (!user && (fields & 3u))) {
        return StepResult::Unsupported;
    }
    const Word value = immediate ? std::rotr(Bits(instruction, 0, 8),
                                            static_cast<int>(Bits(instruction, 8, 4) * 2u))
                                 : state.r[rm];
    if (!user && (fields & 8u) && (value & Jazelle)) {
        return StepResult::Unsupported;
    }
    const Word mask = (fields & 8u ? Negative | Zero | Carry | Overflow | Saturation : 0) |
                      (fields & 4u ? GreaterEqual : 0) |
                      (fields & 2u ? AlternateEndian : 0);
    state.cpsr = (state.cpsr & ~mask) | (value & mask);
    return Next(state, 4);
}

Word ReverseBytes(Word value) {
    return (value >> 24) | (value << 24) | ((value >> 8) & 0x0000ff00u) |
           ((value << 8) & 0x00ff0000u);
}

Word ReverseHalfwords(Word value) {
    return ((value >> 8) & 0x00ff00ffu) | ((value << 8) & 0xff00ff00u);
}

StepResult ArmParallel(State& state, Word instruction) {
    const unsigned mode = Bits(instruction, 20, 3);
    const unsigned op = Bits(instruction, 5, 3);
    const unsigned rn = Bits(instruction, 16, 4);
    const unsigned rd = Bits(instruction, 12, 4);
    const unsigned rm = Bits(instruction, 0, 4);
    if (!(mode & 3u) || op == 5 || op == 6 || rn == Pc || rd == Pc || rm == Pc) {
        return StepResult::Unsupported;
    }
    const bool is_unsigned = (mode & 4u) != 0;
    const bool halving = (mode & 3u) == 3;
    const bool saturating = (mode & 3u) == 2;
    const unsigned width = op >= 4 ? 8 : 16;
    const bool exchange = op == 1 || op == 2;
    Word result = 0;
    Word ge = 0;
    for (unsigned offset = 0; offset < 32; offset += width) {
        const unsigned rhs_offset = exchange ? offset ^ 16u : offset;
        const auto subtract = op == 3 || op == 7 || (exchange && (offset != 0) == (op == 2));
        const Word lhs = state.r[rn] >> offset;
        const Word rhs = state.r[rm] >> rhs_offset;
        const auto a = is_unsigned ? std::int64_t{Bits(lhs, 0, width)}
                                   : Signed(SignExtend(lhs, width));
        const auto b = is_unsigned ? std::int64_t{Bits(rhs, 0, width)}
                                   : Signed(SignExtend(rhs, width));
        auto mathematical = subtract ? a - b : a + b;
        if (saturating) {
            mathematical = Clamp(mathematical, width, is_unsigned);
        } else if (halving) {
            mathematical >>= 1;
        } else {
            const std::int64_t threshold = is_unsigned && !subtract ? (1u << width) : 0;
            if (mathematical >= threshold) {
                ge |= (width == 16 ? 3u : 1u) << (16u + offset / 8u);
            }
        }
        result |= Bits(static_cast<Word>(mathematical), 0, width) << offset;
    }
    if (!saturating && !halving) {
        state.cpsr = (state.cpsr & ~GreaterEqual) | ge;
    }
    state.r[rd] = result;
    return Next(state, 4);
}

StepResult ArmSaturate(State& state, Word instruction, bool halves) {
    const unsigned rd = Bits(instruction, 12, 4);
    const unsigned rm = Bits(instruction, 0, 4);
    if (rd == Pc || rm == Pc) {
        return StepResult::Unsupported;
    }
    const bool is_unsigned = Bit(instruction, 22);
    const unsigned width = Bits(instruction, 16, halves ? 4 : 5) + (is_unsigned ? 0 : 1);
    if (halves) {
        const auto lo = SignedHalf(state.r[rm], false);
        const auto hi = SignedHalf(state.r[rm], true);
        const auto sat_lo = Clamp(lo, width, is_unsigned);
        const auto sat_hi = Clamp(hi, width, is_unsigned);
        state.r[rd] = (static_cast<Word>(sat_hi) << 16) | (static_cast<Word>(sat_lo) & 0xffffu);
        SetQ(state, lo != sat_lo || hi != sat_hi);
    } else {
        const auto shifted = Shift(state.r[rm], Bit(instruction, 6) ? 2 : 0,
                                   Bits(instruction, 7, 5), false, true).value;
        const auto raw = Signed(shifted);
        const auto saturated = Clamp(raw, width, is_unsigned);
        state.r[rd] = static_cast<Word>(saturated);
        SetQ(state, saturated != raw);
    }
    return Next(state, 4);
}

StepResult ArmMediaMultiply(State& state, Word instruction) {
    const unsigned rd = Bits(instruction, 16, 4);
    const unsigned ra = Bits(instruction, 12, 4);
    const unsigned rm = Bits(instruction, 8, 4);
    const unsigned rn = Bits(instruction, 0, 4);
    if (rd == Pc || rm == Pc || rn == Pc) {
        return StepResult::Unsupported;
    }
    const Word product_encoding = instruction & 0x0ff00090u;
    const Word high_encoding = instruction & 0x0ff000d0u;
    if (product_encoding == 0x07000010u || product_encoding == 0x07400010u) {
        const Word lhs = state.r[rn];
        const Word rhs = Bit(instruction, 5) ? std::rotr(state.r[rm], 16) : state.r[rm];
        const auto low_product = SignedHalf(lhs, false) * SignedHalf(rhs, false);
        const auto high_product = SignedHalf(lhs, true) * SignedHalf(rhs, true);
        const auto products = low_product + (Bit(instruction, 6) ? -high_product : high_product);
        if (product_encoding == 0x07400010u) {
            if (ra == Pc || ra == rd) {
                return StepResult::Unsupported;
            }
            AccumulateLong(state, ra, rd, products);
        } else {
            StoreSignedSum(state, rd, products + (ra == Pc ? 0 : Signed(state.r[ra])));
        }
    } else if (high_encoding == 0x07500010u || high_encoding == 0x075000d0u) {
        const bool subtract = high_encoding == 0x075000d0u;
        if (subtract && ra == Pc) {
            return StepResult::Unsupported;
        }
        const auto accumulator = ra == Pc ? std::uint64_t{0} : std::uint64_t{state.r[ra]} << 32;
        const auto product = static_cast<std::uint64_t>(Signed(state.r[rn]) * Signed(state.r[rm]));
        const auto result = accumulator + (subtract ? std::uint64_t{0} - product : product) +
                            (Bit(instruction, 5) ? std::uint64_t{0x80000000} : 0);
        state.r[rd] = static_cast<Word>(result >> 32);
    } else if ((instruction & 0x0ff000f0u) == 0x07800010u) {
        Word sum = ra == Pc ? 0 : state.r[ra];
        for (unsigned offset = 0; offset < 32; offset += 8) {
            const auto a = Bits(state.r[rn], offset, 8);
            const auto b = Bits(state.r[rm], offset, 8);
            sum += a >= b ? a - b : b - a;
        }
        state.r[rd] = sum;
    } else {
        return StepResult::Unsupported;
    }
    return Next(state, 4);
}

StepResult ArmMedia(State& state, Word instruction) {
    if ((instruction & 0x0f800f10u) == 0x06000f10u) {
        return ArmParallel(state, instruction);
    }
    if ((instruction & 0x0fa00030u) == 0x06a00010u) {
        return ArmSaturate(state, instruction, false);
    }
    if ((instruction & 0x0fb00ff0u) == 0x06a00f30u) {
        return ArmSaturate(state, instruction, true);
    }
    if (Bit(instruction, 24)) {
        return ArmMediaMultiply(state, instruction);
    }
    const unsigned rd = Bits(instruction, 12, 4);
    const unsigned rm = Bits(instruction, 0, 4);
    if (rd == Pc || rm == Pc) {
        return StepResult::Unsupported;
    }
    const Word source = state.r[rm];
    const Word signature = instruction & 0x0fff0ff0u;
    if (signature == 0x06bf0f30u) {
        state.r[rd] = ReverseBytes(source);
    } else if (signature == 0x06bf0fb0u) {
        state.r[rd] = ReverseHalfwords(source);
    } else if (signature == 0x06ff0fb0u) {
        state.r[rd] = SignExtend(ReverseHalfwords(source), 16);
    } else if ((instruction & 0x0ff00ff0u) == 0x06800fb0u) {
        const unsigned rn = Bits(instruction, 16, 4);
        if (rn == Pc) {
            return StepResult::Unsupported;
        }
        Word result = 0;
        for (unsigned offset = 0; offset < 32; offset += 8) {
            const Word operand = Bit(state.cpsr, 16 + offset / 8) ? state.r[rn] : source;
            result |= Bits(operand, offset, 8) << offset;
        }
        state.r[rd] = result;
    } else if ((instruction & 0x0ff00030u) == 0x06800010u) {
        const unsigned rn = Bits(instruction, 16, 4);
        if (rn == Pc) {
            return StepResult::Unsupported;
        }
        const bool top = Bit(instruction, 6);
        const Word shifted = Shift(source, top ? 2 : 0, Bits(instruction, 7, 5), false, true).value;
        const Word keep = top ? 0xffff0000u : 0xffffu;
        state.r[rd] = (state.r[rn] & keep) | (shifted & ~keep);
    } else if ((instruction & 0x0f8003f0u) == 0x06800070u) {
        const unsigned op = Bits(instruction, 20, 3);
        if (op == 1 || op == 5) {
            return StepResult::Unsupported;
        }
        const Word rotated = std::rotr(source, static_cast<int>(Bits(instruction, 10, 2) * 8u));
        const unsigned rn = Bits(instruction, 16, 4);
        const Word accumulator = rn == Pc ? 0u : state.r[rn];
        const bool sign = op < 4;
        if ((op & 3u) == 0) {
            const Word lo = sign ? SignExtend(rotated, 8) : Bits(rotated, 0, 8);
            const Word hi = sign ? SignExtend(rotated >> 16, 8) : Bits(rotated, 16, 8);
            state.r[rd] = ((hi + (accumulator >> 16)) << 16) | ((lo + accumulator) & 0xffffu);
        } else {
            const auto width = (op & 1u) ? 16u : 8u;
            const Word extended = sign ? SignExtend(rotated, width) : Bits(rotated, 0, width);
            state.r[rd] = extended + accumulator;
        }
    } else {
        return StepResult::Unsupported;
    }
    return Next(state, 4);
}

StepResult ThumbAlu(State& state, Word instruction) {
    const unsigned op = Bits(instruction, 6, 4);
    const unsigned rd = Bits(instruction, 0, 3);
    const Word lhs = state.r[rd];
    const Word rhs = state.r[Bits(instruction, 3, 3)];
    const bool carry = (state.cpsr & Carry) != 0;
    Arithmetic arithmetic{};
    switch (op) {
    case 0: state.r[rd] = lhs & rhs; break;
    case 1: state.r[rd] = lhs ^ rhs; break;
    case 2: case 3: case 4: case 7: {
        const auto shift = Shift(lhs, op == 7 ? 3 : op - 2, rhs & 255u, carry, false);
        SetNzc(state, shift);
        state.r[rd] = shift.value;
        return Next(state, 2);
    }
    case 5: arithmetic = Add(lhs, rhs, carry); break;
    case 6: arithmetic = Add(lhs, ~rhs, carry); break;
    case 8: SetNz(state, lhs & rhs); return Next(state, 2);
    case 9: arithmetic = Add(0, ~rhs, true); break;
    case 10: SetNzcv(state, Add(lhs, ~rhs, true)); return Next(state, 2);
    case 11: SetNzcv(state, Add(lhs, rhs, false)); return Next(state, 2);
    case 12: state.r[rd] = lhs | rhs; break;
    case 13: state.r[rd] = lhs * rhs; break;
    case 14: state.r[rd] = lhs & ~rhs; break;
    case 15: state.r[rd] = ~rhs; break;
    }
    if (op == 5 || op == 6 || op == 9) {
        SetNzcv(state, arithmetic);
        state.r[rd] = arithmetic.value;
    } else {
        SetNz(state, state.r[rd]);
    }
    return Next(state, 2);
}

StepResult ThumbHigh(State& state, Word instruction) {
    const unsigned op = Bits(instruction, 8, 2);
    const unsigned rd = Bits(instruction, 0, 3) | (Bits(instruction, 7, 1) << 3);
    const unsigned rm = Bits(instruction, 3, 4);
    const Word rhs = ReadReg(state, rm, 4);
    if (op == 3) {
        if (Bits(instruction, 0, 3) != 0 || (rd >= 8 && rm == Pc)) {
            return StepResult::Unsupported;
        }
        if (rd >= 8) {
            state.r[Link] = (state.r[Pc] + 2u) | 1u;
        }
        BranchExchange(state, rhs);
        return StepResult::Executed;
    }
    const Word lhs = ReadReg(state, rd, 4);
    if (op == 1) {
        if ((rd < 8 && rm < 8) || rd == Pc || rm == Pc) {
            return StepResult::Unsupported;
        }
        SetNzcv(state, Add(lhs, ~rhs, true));
        return Next(state, 2);
    }
    if (op == 0 && rd == Pc && rm == Pc) {
        return StepResult::Unsupported;
    }
    const Word result = op == 0 ? lhs + rhs : rhs;
    if (rd == Pc) {
        state.r[Pc] = result & ~Word{1};
        return StepResult::Executed;
    }
    state.r[rd] = result;
    return Next(state, 2);
}

}  // namespace

StepResult StepThreadPointer(State& state, std::uint32_t instruction,
                             std::uint32_t read_only_thread_pointer) {
    const unsigned condition = instruction >> 28;
    const unsigned rd = Bits(instruction, 12, 4);
    if ((instruction & 0x0fff0fffu) != 0x0e1d0f70u || condition == 15 || rd == Pc ||
        (state.cpsr & (ModeMask | Jazelle | Thumb)) != UserMode || (state.r[Pc] & 3u)) {
        return StepResult::Unsupported;
    }
    if (Condition(state.cpsr, condition)) {
        state.r[rd] = read_only_thread_pointer;
    }
    return Next(state, 4);
}

StepResult StepArm(State& state, const Memory& memory, std::uint32_t instruction) {
    const unsigned condition = instruction >> 28;
    if (condition == 15) {
        if ((instruction & ~AlternateEndian) == 0xf1010000u) {
            state.cpsr = (state.cpsr & ~AlternateEndian) | (instruction & AlternateEndian);
            return Next(state, 4);
        }
        if (Bits(instruction, 25, 3) != 5) {
            return StepResult::Unsupported;
        }
        const Word offset = (SignExtend(instruction, 24) << 2) | (Bits(instruction, 24, 1) << 1);
        const Word address = state.r[Pc] + 8u + offset;
        state.r[Link] = state.r[Pc] + 4u;
        BranchExchange(state, address | 1u);
        return StepResult::Executed;
    }
    if (!Condition(state.cpsr, condition)) {
        return Next(state, 4);
    }

    const Word branch = instruction & 0x0ffffff0u;
    if (branch == 0x012fff10u || branch == 0x012fff30u) {
        const unsigned rm = Bits(instruction, 0, 4);
        if (rm == Pc && branch == 0x012fff30u) {
            return StepResult::Unsupported;
        }
        const Word target = ReadReg(state, rm, 8);
        if (branch == 0x012fff30u) {
            state.r[Link] = state.r[Pc] + 4u;
        }
        BranchExchange(state, target);
        return StepResult::Executed;
    }
    if ((instruction & 0x0fff0ff0u) == 0x016f0f10u) {
        const unsigned rd = Bits(instruction, 12, 4);
        const unsigned rm = Bits(instruction, 0, 4);
        if (rd == Pc || rm == Pc) {
            return StepResult::Unsupported;
        }
        state.r[rd] = static_cast<Word>(std::countl_zero(state.r[rm]));
        return Next(state, 4);
    }
    // ARMv6K's NOP and YIELD hints do not require a change to integer state.
    if ((instruction & 0x0ffffffeu) == 0x0320f000u) {
        return Next(state, 4);
    }
    if ((instruction & 0x0fff0fffu) == 0x010f0000u) {
        const unsigned rd = Bits(instruction, 12, 4);
        if (rd == Pc) {
            return StepResult::Unsupported;
        }
        state.r[rd] = state.cpsr;
        return Next(state, 4);
    }
    if ((instruction & 0x0ff0fff0u) == 0x0120f000u ||
        (instruction & 0x0ff0f000u) == 0x0320f000u) {
        return ArmWriteStatus(state, instruction);
    }
    if ((instruction & 0x0f900090u) == 0x01000080u) {
        return ArmDspMultiply(state, instruction);
    }
    if ((instruction & 0x0f900ff0u) == 0x01000050u) {
        return ArmSaturatingAdd(state, instruction);
    }

    switch (Bits(instruction, 25, 3)) {
    case 0:
        if ((instruction & 0x0fc000f0u) == 0x00000090u ||
            (instruction & 0x0f8000f0u) == 0x00800090u) {
            return ArmMultiply(state, instruction);
        }
        if ((instruction & 0x0e000090u) == 0x00000090u && Bits(instruction, 5, 2) != 0) {
            return ArmTransfer(state, memory, instruction, true);
        }
        if ((instruction & 0x0e000090u) == 0x00000090u) {
            return StepResult::Unsupported;
        }
        return ArmDataProcessing(state, instruction);
    case 1:
        return ArmDataProcessing(state, instruction);
    case 2:
        return ArmTransfer(state, memory, instruction, false);
    case 3:
        return Bit(instruction, 4) ? ArmMedia(state, instruction)
                                   : ArmTransfer(state, memory, instruction, false);
    case 4: {
        const unsigned base = Bits(instruction, 16, 4);
        const Word registers = Bits(instruction, 0, 16);
        const bool writeback = Bit(instruction, 21);
        const bool load = Bit(instruction, 20);
        if (Bit(instruction, 22) || (writeback && Bit(registers, base))) {
            return StepResult::Unsupported;
        }
        return MultipleTransfer(state, memory, base, registers, load, writeback,
                                Bit(instruction, 23), Bit(instruction, 24), 4);
    }
    case 5: {
        const Word offset = SignExtend(instruction, 24) << 2;
        if (Bit(instruction, 24)) {
            state.r[Link] = state.r[Pc] + 4u;
        }
        state.r[Pc] += 8u + offset;
        return StepResult::Executed;
    }
    case 6:
        return StepResult::Unsupported;
    case 7:
        return Bit(instruction, 24) ? StepResult::Supervisor : StepResult::Unsupported;
    }
    return StepResult::Unsupported;
}

StepResult StepThumb(State& state, const Memory& memory, std::uint16_t instruction) {
    const unsigned group = instruction >> 13;
    const unsigned low = Bits(instruction, 0, 3);
    const unsigned middle = Bits(instruction, 3, 3);
    switch (group) {
    case 0: {
        const auto kind = Bits(instruction, 11, 2);
        const auto operand = Bits(instruction, 6, 3);
        if (kind == 3) {
            const Word rhs = Bit(instruction, 10) ? operand : state.r[operand];
            const Word lhs = state.r[middle];
            const auto result = Bit(instruction, 9) ? Add(lhs, ~rhs, true) : Add(lhs, rhs, false);
            state.r[low] = result.value;
            SetNzcv(state, result);
        } else {
            const Word value = state.r[middle];
            const auto result = Shift(value, kind, Bits(instruction, 6, 5),
                                      (state.cpsr & Carry) != 0, true);
            state.r[low] = result.value;
            SetNzc(state, result);
        }
        return Next(state, 2);
    }
    case 1: {
        const auto op = Bits(instruction, 11, 2);
        const auto rd = Bits(instruction, 8, 3);
        const Word immediate = Bits(instruction, 0, 8);
        if (op == 0) {
            state.r[rd] = immediate;
            SetNz(state, immediate);
        } else {
            const Word value = state.r[rd];
            const auto result = op == 2 ? Add(value, immediate, false) : Add(value, ~immediate, true);
            if (op != 1) {
                state.r[rd] = result.value;
            }
            SetNzcv(state, result);
        }
        return Next(state, 2);
    }
    case 2:
        switch (Bits(instruction, 10, 3)) {
        case 0: return ThumbAlu(state, instruction);
        case 1: return ThumbHigh(state, instruction);
        case 2: case 3: {
            const auto rd = Bits(instruction, 8, 3);
            const Word address = ((state.r[Pc] + 4u) & ~Word{3}) + Bits(instruction, 0, 8) * 4u;
            return SingleTransfer(state, memory, {address, rd, 4, true}, 2);
        }
        default: {
            constexpr std::array sizes{4u, 2u, 1u, 1u, 4u, 2u, 1u, 2u};
            const auto op = Bits(instruction, 9, 3);
            const Word address = state.r[middle] + state.r[Bits(instruction, 6, 3)];
            return SingleTransfer(state, memory,
                                  {address, low, sizes[op], op >= 3, op == 3 || op == 7}, 2);
        }
        }
    case 3: {
        const unsigned size = Bit(instruction, 12) ? 1u : 4u;
        const Word address = state.r[middle] + Bits(instruction, 6, 5) * size;
        return SingleTransfer(state, memory, {address, low, size, Bit(instruction, 11)}, 2);
    }
    case 4: {
        if (Bit(instruction, 12)) {
            const Word address = state.r[Stack] + Bits(instruction, 0, 8) * 4u;
            const unsigned rd = Bits(instruction, 8, 3);
            return SingleTransfer(state, memory, {address, rd, 4, Bit(instruction, 11)}, 2);
        }
        const Word address = state.r[middle] + Bits(instruction, 6, 5) * 2u;
        return SingleTransfer(state, memory, {address, low, 2, Bit(instruction, 11)}, 2);
    }
    case 5:
        if (!Bit(instruction, 12)) {
            const unsigned rd = Bits(instruction, 8, 3);
            const Word base = Bit(instruction, 11) ? state.r[Stack] : (state.r[Pc] + 4u) & ~Word{3};
            state.r[rd] = base + Bits(instruction, 0, 8) * 4u;
            return Next(state, 2);
        }
        if ((instruction & 0xff00u) == 0xb000u) {
            const Word offset = Bits(instruction, 0, 7) * 4u;
            state.r[Stack] += Bit(instruction, 7) ? 0u - offset : offset;
            return Next(state, 2);
        }
        if ((instruction & 0xff00u) == 0xb200u) {
            const unsigned op = Bits(instruction, 6, 2);
            const unsigned width = (op & 1u) ? 8u : 16u;
            const Word value = state.r[middle];
            state.r[low] = op < 2 ? SignExtend(value, width) : Bits(value, 0, width);
            return Next(state, 2);
        }
        if ((instruction & 0xfff7u) == 0xb650u) {
            state.cpsr = (state.cpsr & ~AlternateEndian) | (Bit(instruction, 3) ? AlternateEndian : 0);
            return Next(state, 2);
        }
        if ((instruction & 0xff00u) == 0xba00u) {
            const Word value = state.r[middle];
            switch (Bits(instruction, 6, 2)) {
            case 0: state.r[low] = ReverseBytes(value); break;
            case 1: state.r[low] = ReverseHalfwords(value); break;
            case 3: state.r[low] = SignExtend(ReverseHalfwords(value), 16); break;
            default: return StepResult::Unsupported;
            }
            return Next(state, 2);
        }
        if ((instruction & 0xf600u) == 0xb400u) {
            const bool pop = Bit(instruction, 11);
            const Word registers = Bits(instruction, 0, 8) |
                                   (Bit(instruction, 8) ? 1u << (pop ? Pc : Link) : 0u);
            return MultipleTransfer(state, memory, Stack, registers, pop, true, pop, !pop, 2);
        }
        return StepResult::Unsupported;
    case 6:
        if (!Bit(instruction, 12)) {
            const bool load = Bit(instruction, 11);
            const unsigned base = Bits(instruction, 8, 3);
            const Word registers = Bits(instruction, 0, 8);
            const bool includes_base = Bit(registers, base);
            if (!load && includes_base && (registers & ((1u << base) - 1u))) {
                return StepResult::Unsupported;
            }
            return MultipleTransfer(state, memory, base, registers, load, !load || !includes_base,
                                    true, false, 2);
        } else {
            const unsigned condition = Bits(instruction, 8, 4);
            if (condition >= 14) {
                return condition == 15 ? StepResult::Supervisor : StepResult::Unsupported;
            }
            if (!Condition(state.cpsr, condition)) {
                return Next(state, 2);
            }
            state.r[Pc] += 4u + (SignExtend(instruction, 8) << 1);
            return StepResult::Executed;
        }
    case 7:
        switch (Bits(instruction, 11, 2)) {
        case 0:
            state.r[Pc] += 4u + (SignExtend(instruction, 11) << 1);
            return StepResult::Executed;
        case 2:
            // The ARMv6 Thumb prefix puts the signed high half of the target in LR.
            state.r[Link] = state.r[Pc] + 4u + (SignExtend(instruction, 11) << 12);
            return Next(state, 2);
        default: {
            const bool arm = !Bit(instruction, 12);
            if (arm && Bit(instruction, 0)) {
                return StepResult::Unsupported;
            }
            const Word address = state.r[Link] + Bits(instruction, 0, 11) * 2u;
            state.r[Link] = (state.r[Pc] + 2u) | 1u;
            BranchExchange(state, arm ? address & ~Word{3} : address | 1u);
            return StepResult::Executed;
        }
        }
    }
    return StepResult::Unsupported;
}

}  // namespace RgdsArm11
