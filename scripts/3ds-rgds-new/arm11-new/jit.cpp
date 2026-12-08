#include "jit.h"
#include "jit-vfp.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__aarch64__) && (defined(__linux__) || defined(__APPLE__))
#include <sys/mman.h>
#define RGDS_ARM11_EXECUTABLE_MAPPINGS 1
#else
#define RGDS_ARM11_EXECUTABLE_MAPPINGS 0
#endif

namespace RgdsArm11 {
namespace {

constexpr unsigned Always = 14;
constexpr unsigned ProgramCounter = 15;
constexpr unsigned LinkRegister = 14;
constexpr unsigned StackPointer = 13;
constexpr unsigned ThumbBit = 1u << 5;
constexpr unsigned BigEndianBit = 1u << 9;
constexpr unsigned MaxInstructions = 64;
constexpr unsigned MaxPreparedReads = MaxInstructions + 14;
constexpr std::uint32_t CodePageMask = ~0xfffu;

enum class Op {
    And, Xor, Sub, ReverseSub, Add, AddCarry, SubCarry, ReverseSubCarry,
    Or, Move, BitClear, MoveNot, Multiply, MultiplyAdd,
    Hint, CountLeadingZeros, ReverseBytes, ReverseHalfwords, ReverseSignedHalfword,
    Extend, ExtendPair, Pack, Select, MultiplyLong, MultiplyHalfwords,
};

enum class Shift { Left, Right, Arithmetic, Rotate };

struct Operand {
    bool immediate{};
    std::uint32_t constant{};
    bool immediate_carry{};
    unsigned reg{};
    Shift shift{};
    unsigned amount{};
    bool register_amount{};
    unsigned amount_register{};
};

struct DataInstruction {
    Op op{};
    unsigned destination{};
    unsigned lhs{};
    Operand rhs{};
    bool sets_flags{};
    unsigned condition{Always};
    unsigned accumulator{};
    unsigned options{};
};

struct DirectBranch {
    std::int32_t offset_from_next{};
    unsigned condition{Always};
    bool link{};
    std::optional<unsigned> exchange_register{};
    bool direct_thumb{};
};

struct LiteralInstruction {
    unsigned destination{};
    std::int32_t displacement{};
    unsigned condition{Always};
};

struct EntryReadInstruction {
    unsigned destination{};
    unsigned base{};
    unsigned width{};
    unsigned condition{};
    std::int32_t displacement{};
    unsigned register_list{};
    bool writeback{};
    bool decrement{};
};

struct DirectReadInstruction {
    unsigned destination{};
    unsigned base{};
    unsigned width{};
    unsigned condition{Always};
    Operand offset{};
    bool sign_extend{};
    bool subtract{};
    bool postindex{};
    bool writeback{};
};

std::optional<DirectReadInstruction> DecodeDirectRead(std::uint32_t word, bool thumb) {
    DirectReadInstruction read;
    if (thumb) {
        read.destination = word & 7;
        read.base = (word >> 3) & 7;
        if ((word & 0xf000) == 0x5000) {
            const auto op = (word >> 9) & 7;
            constexpr unsigned widths[] = {0, 0, 0, 1, 4, 2, 1, 2};
            read.width = widths[op];
            if (!read.width) return {};
            read.sign_extend = op == 3 || op == 7;
            read.offset.reg = (word >> 6) & 7;
        } else if ((word & 0xf800) == 0x9800) {
            read.destination = (word >> 8) & 7;
            read.base = 13;
            read.width = 4;
            read.offset = Operand{.immediate = true, .constant = (word & 255) * 4};
        } else {
            const auto op = word & 0xf800;
            if (op == 0x6800) read.width = 4;
            else if (op == 0x7800) read.width = 1;
            else if (op == 0x8800) read.width = 2;
            else return {};
            read.offset = Operand{.immediate = true, .constant = ((word >> 6) & 31) * read.width};
        }
        return read;
    }

    read.condition = word >> 28;
    read.destination = (word >> 12) & 15;
    read.base = (word >> 16) & 15;
    read.subtract = !(word & (1u << 23));
    read.postindex = !(word & (1u << 24));
    const bool writeback_bit = word & (1u << 21);
    read.writeback = read.postindex || writeback_bit;
    if (read.condition > Always || read.base == ProgramCounter ||
        read.destination == ProgramCounter || (read.postindex && writeback_bit) ||
        (read.writeback && read.base == read.destination)) return {};

    if ((word & 0x0c100000) == 0x04100000) {
        read.width = word & (1u << 22) ? 1 : 4;
        if (word & (1u << 25)) {
            if (word & 0x10) return {};
            read.offset = Operand{.reg = word & 15, .shift = static_cast<Shift>((word >> 5) & 3),
                                  .amount = (word >> 7) & 31};
        } else {
            read.offset = Operand{.immediate = true, .constant = word & 0xfff};
        }
    } else if ((word & 0x0e100090) == 0x00100090 && (word & 0x60)) {
        const auto op = (word >> 5) & 3;
        read.width = op == 2 ? 1 : 2;
        read.sign_extend = op != 1;
        if (word & (1u << 22)) {
            read.offset = Operand{.immediate = true, .constant = ((word >> 4) & 0xf0) | (word & 15)};
        } else {
            if (word & 0xf00) return {};
            read.offset.reg = word & 15;
        }
    } else {
        return {};
    }
    if (!read.offset.immediate && read.offset.reg == ProgramCounter) return {};
    return read;
}

std::optional<EntryReadInstruction> DecodeEntryRead(std::uint32_t word) {
    const unsigned condition = word >> 28;
    const unsigned base = (word >> 16) & 15;
    if (condition > Always || base == ProgramCounter) {
        return {};
    }

    // LDM with S clear. Stores and exception-return forms stay with the
    // original executor. A base in the list is supported without writeback.
    if ((word & 0x0e500000) == 0x08100000) {
        const unsigned list = word & 0xffff;
        const bool writeback = word & 0x200000;
        if (!list || (writeback && (list & (1u << base)))) {
            return {};
        }
        const bool decrement = !(word & 0x800000);
        const bool before = word & 0x1000000;
        const auto transfer_bytes = static_cast<std::int32_t>(std::popcount(list)) * 4;
        const auto displacement = decrement ? -transfer_bytes + (before ? 0 : 4) : (before ? 4 : 0);
        return EntryReadInstruction{.base = base, .width = 4, .condition = condition,
                                    .displacement = displacement, .register_list = list,
                                    .writeback = writeback, .decrement = decrement};
    }

    // Immediate, pre-indexed ARM LDR/LDRB with no base writeback.
    if ((word & 0x0f300000) != 0x05100000) {
        return {};
    }
    const unsigned destination = (word >> 12) & 15;
    const bool byte = word & (1u << 22);
    if (destination == ProgramCounter && byte) {
        return {};
    }
    const auto magnitude = static_cast<std::int32_t>(word & 0xfff);
    return EntryReadInstruction{destination, base, byte ? 1u : 4u, condition,
                                word & (1u << 23) ? magnitude : -magnitude};
}

bool ConditionPassed(unsigned condition, std::uint32_t cpsr) {
    const bool negative = (cpsr >> 31) & 1;
    const bool zero = (cpsr >> 30) & 1;
    const bool carry = (cpsr >> 29) & 1;
    const bool overflow = (cpsr >> 28) & 1;
    bool positive;
    switch (condition >> 1) {
    case 0: positive = zero; break;
    case 1: positive = carry; break;
    case 2: positive = negative; break;
    case 3: positive = overflow; break;
    case 4: positive = carry && !zero; break;
    case 5: positive = negative == overflow; break;
    case 6: positive = !zero && negative == overflow; break;
    default: return condition == Always;
    }
    return positive != static_cast<bool>(condition & 1);
}

std::optional<LiteralInstruction> DecodeLiteral(std::uint32_t word, bool thumb) {
    if (thumb) {
        if ((word & 0xfffff800) == 0x4800) {
            return LiteralInstruction{(word >> 8) & 7, static_cast<std::int32_t>(word & 255) * 4};
        }
    } else if ((word & 0x0f7f0000) == 0x051f0000 && word >> 28 <= Always) {
        const unsigned destination = (word >> 12) & 15;
        if (destination != ProgramCounter) {
            const auto magnitude = static_cast<std::int32_t>(word & 0xfff);
            return LiteralInstruction{destination, word & 0x800000 ? magnitude : -magnitude,
                                      word >> 28};
        }
    }
    return {};
}

bool UsesLhs(Op op) {
    return op != Op::Move && op != Op::MoveNot;
}

bool IsLogical(Op op) {
    return op == Op::And || op == Op::Xor || op == Op::Or || op == Op::Move ||
           op == Op::BitClear || op == Op::MoveNot || op == Op::Multiply ||
           op == Op::MultiplyAdd;
}

bool ReadsCarry(Op op) {
    return op == Op::AddCarry || op == Op::SubCarry || op == Op::ReverseSubCarry;
}

std::optional<DataInstruction> DecodeArmExtended(std::uint32_t word) {
    const unsigned condition = word >> 28;
    const unsigned destination = (word >> 12) & 15;
    const unsigned source = word & 15;
    const unsigned base = (word >> 16) & 15;
    const auto lhs = Operand{.reg = source};
    if ((word & 0x0ffffffe) == 0x0320f000) {
        return DataInstruction{.op = Op::Hint, .condition = condition};
    }
    if ((word & 0x0f8000f0) == 0x00800090 || (word & 0x0f900090) == 0x01000080) {
        const bool wide = (word & 0x00800000) != 0;
        const unsigned second = (word >> 8) & 15;
        const unsigned kind = (word >> 21) & 3;
        if (source == ProgramCounter || second == ProgramCounter || destination == ProgramCounter ||
            base == ProgramCounter || ((wide || kind == 2) && base == destination) ||
            (!wide && (kind == 3 || (kind == 1 && (word & 32))) && destination != 0)) {
            return {};
        }
        return DataInstruction{wide ? Op::MultiplyLong : Op::MultiplyHalfwords,
                               destination, source, Operand{.reg = second},
                               wide && (word & 0x00100000), condition, base, word};
    }
    if (destination == ProgramCounter || source == ProgramCounter) return {};
    switch (word & 0x0fff0ff0) {
    case 0x016f0f10:
        return DataInstruction{Op::CountLeadingZeros, destination, 0, lhs, false, condition};
    case 0x06bf0f30:
        return DataInstruction{Op::ReverseBytes, destination, 0, lhs, false, condition};
    case 0x06bf0fb0:
        return DataInstruction{Op::ReverseHalfwords, destination, 0, lhs, false, condition};
    case 0x06ff0fb0:
        return DataInstruction{Op::ReverseSignedHalfword, destination, 0, lhs, false, condition};
    }
    if ((word & 0x0f8003f0) == 0x06800070) {
        const auto kind = (word >> 20) & 7;
        if (kind == 1 || kind == 5) return {};
        const auto op = (kind & 3) == 0 ? Op::ExtendPair : Op::Extend;
        return DataInstruction{op, destination, base,
                               Operand{.reg = source, .amount = ((word >> 10) & 3) * 8},
                               false, condition, 0, kind};
    }
    if (base != ProgramCounter && (word & 0x0ff00ff0) == 0x06800fb0) {
        return DataInstruction{Op::Select, destination, base, lhs, false, condition};
    }
    if (base != ProgramCounter && (word & 0x0ff00030) == 0x06800010) {
        const auto shift = word & 64 ? Shift::Arithmetic : Shift::Left;
        return DataInstruction{Op::Pack, destination, base,
                               Operand{.reg = source, .shift = shift, .amount = (word >> 7) & 31},
                               false, condition};
    }
    return {};
}

std::optional<DataInstruction> DecodeArm(std::uint32_t word) {
    const unsigned condition = word >> 28;
    const bool immediate = word & (1u << 25);
    if (condition > Always) return {};
    if (const auto extended = DecodeArmExtended(word)) return extended;
    if (word & 0x0c000000) {
        return {};
    }
    if ((word & 0x0fc000f0) == 0x00000090) {
        const unsigned destination = (word >> 16) & 15;
        const unsigned accumulator = (word >> 12) & 15;
        const unsigned lhs = word & 15;
        const unsigned rhs = (word >> 8) & 15;
        const bool accumulate = word & (1u << 21);
        if (destination == ProgramCounter || lhs == ProgramCounter || rhs == ProgramCounter ||
            accumulator == ProgramCounter || (!accumulate && accumulator != 0)) {
            return {};
        }
        const auto op = accumulate ? Op::MultiplyAdd : Op::Multiply;
        return DataInstruction{op, destination, lhs, Operand{.reg = rhs},
                               (word & (1u << 20)) != 0, condition, accumulator};
    }
    // Register-offset loads and the remaining multiply families share these bits.
    if (!immediate && (word & 0x90) == 0x90) {
        return {};
    }

    constexpr Op operations[] = {
        Op::And, Op::Xor, Op::Sub, Op::ReverseSub, Op::Add, Op::AddCarry, Op::SubCarry,
        Op::ReverseSubCarry, Op::And, Op::Xor, Op::Sub, Op::Add, Op::Or, Op::Move,
        Op::BitClear, Op::MoveNot,
    };
    const unsigned opcode = (word >> 21) & 15;
    const bool sets_flags = word & (1u << 20);
    const bool test = opcode >= 8 && opcode <= 11;
    const unsigned destination = (word >> 12) & 15;
    const unsigned lhs = (word >> 16) & 15;
    const auto op = operations[opcode];
    if ((test && (!sets_flags || destination != 0)) || destination == ProgramCounter ||
        (UsesLhs(op) ? lhs == ProgramCounter : lhs != 0)) {
        return {};
    }

    Operand rhs{};
    if (immediate) {
        const unsigned rotation = ((word >> 8) & 15) * 2;
        rhs.immediate = true;
        rhs.constant = std::rotr(word & 0xff, static_cast<int>(rotation));
        rhs.immediate_carry = rotation != 0;
    } else {
        rhs.reg = word & 15;
        if (rhs.reg == ProgramCounter) {
            return {};
        }
        rhs.shift = static_cast<Shift>((word >> 5) & 3);
        rhs.register_amount = word & 0x10;
        if (rhs.register_amount) {
            rhs.amount_register = (word >> 8) & 15;
            if (rhs.amount_register == ProgramCounter) {
                return {};
            }
        } else {
            rhs.amount = (word >> 7) & 31;
        }
    }
    return DataInstruction{op, test ? ProgramCounter : destination, lhs, rhs, sets_flags,
                           condition};
}

Operand Immediate(std::uint32_t value) {
    return Operand{.immediate = true, .constant = value};
}

Operand Register(unsigned reg) {
    return Operand{.reg = reg};
}

std::optional<DataInstruction> DecodeThumb(std::uint32_t word) {
    if (word >> 16) {
        return {};
    }

    const unsigned low = word & 7;
    const unsigned middle = (word >> 3) & 7;
    if ((word & 0xf800) == 0x1800) {
        const unsigned third = (word >> 6) & 7;
        const auto rhs = word & 0x400 ? Immediate(third) : Register(third);
        const auto op = word & 0x200 ? Op::Sub : Op::Add;
        return DataInstruction{op, low, middle, rhs, true};
    }
    if ((word & 0xe000) == 0) {
        const auto shift = static_cast<Shift>((word >> 11) & 3);
        const unsigned amount = (word >> 6) & 31;
        return DataInstruction{Op::Move, low, 0,
                               Operand{.reg = middle, .shift = shift, .amount = amount}, true};
    }
    if ((word & 0xe000) == 0x2000) {
        constexpr Op operations[] = {Op::Move, Op::Sub, Op::Add, Op::Sub};
        const unsigned kind = (word >> 11) & 3;
        const unsigned rd = (word >> 8) & 7;
        return DataInstruction{operations[kind], kind == 1 ? ProgramCounter : rd, rd,
                               Immediate(word & 0xff), true};
    }
    if ((word & 0xfc00) == 0x4000) {
        const Operand rhs = Register(middle);
        const unsigned operation = (word >> 6) & 15;
        if ((operation >= 2 && operation <= 4) || operation == 7) {
            const auto shift = operation == 7 ? Shift::Rotate : static_cast<Shift>(operation - 2);
            return DataInstruction{Op::Move, low, 0,
                                   Operand{.reg = low, .shift = shift, .register_amount = true,
                                           .amount_register = middle}, true};
        }
        switch (operation) {
        case 0: return DataInstruction{Op::And, low, low, rhs, true};
        case 1: return DataInstruction{Op::Xor, low, low, rhs, true};
        case 5: return DataInstruction{Op::AddCarry, low, low, rhs, true};
        case 6: return DataInstruction{Op::SubCarry, low, low, rhs, true};
        case 8: return DataInstruction{Op::And, ProgramCounter, low, rhs, true};
        case 9: return DataInstruction{Op::ReverseSub, low, middle, Immediate(0), true};
        case 10: return DataInstruction{Op::Sub, ProgramCounter, low, rhs, true};
        case 11: return DataInstruction{Op::Add, ProgramCounter, low, rhs, true};
        case 12: return DataInstruction{Op::Or, low, low, rhs, true};
        case 13: return DataInstruction{Op::Multiply, low, low, rhs, true};
        case 14: return DataInstruction{Op::BitClear, low, low, rhs, true};
        case 15: return DataInstruction{Op::MoveNot, low, 0, rhs, true};
        default: return {};
        }
    }
    if ((word & 0xfc00) == 0x4400) {
        const unsigned kind = (word >> 8) & 3;
        const unsigned rd = low | ((word >> 4) & 8);
        const unsigned rm = (word >> 3) & 15;
        if (rd == ProgramCounter || rm == ProgramCounter || kind == 3 ||
            (kind == 1 && rd < 8 && rm < 8)) {
            return {};
        }
        constexpr Op operations[] = {Op::Add, Op::Sub, Op::Move};
        return DataInstruction{operations[kind], kind == 1 ? ProgramCounter : rd, rd,
                               Register(rm), kind == 1};
    }
    if ((word & 0xf800) == 0xa800) {
        return DataInstruction{Op::Add, (word >> 8) & 7, 13, Immediate((word & 0xff) * 4),
                               false};
    }
    if ((word & 0xff00) == 0xb000) {
        return DataInstruction{word & 0x80 ? Op::Sub : Op::Add, 13, 13,
                               Immediate((word & 0x7f) * 4), false};
    }
    if ((word & 0xff00) == 0xb200) {
        constexpr unsigned kind[] = {3, 2, 7, 6}; // SXTH, SXTB, UXTH, UXTB.
        return DataInstruction{Op::Extend, low, ProgramCounter, Register(middle), false,
                               Always, 0, kind[(word >> 6) & 3]};
    }
    if ((word & 0xff00) == 0xba00) {
        switch ((word >> 6) & 3) {
        case 0: return DataInstruction{Op::ReverseBytes, low, 0, Register(middle)};
        case 1: return DataInstruction{Op::ReverseHalfwords, low, 0, Register(middle)};
        case 3: return DataInstruction{Op::ReverseSignedHalfword, low, 0, Register(middle)};
        default: break;
        }
    }
    return {};
}

std::int32_t SignedImmediate(std::uint32_t value, unsigned bits) {
    const auto limit = 1u << (bits - 1);
    return static_cast<std::int32_t>(value ^ limit) - static_cast<std::int32_t>(limit);
}

std::optional<DirectBranch> DecodeBranch(std::uint32_t word, bool thumb) {
    if (thumb) {
        if ((word & 0xfffff800) == 0xe000) {
            return DirectBranch{2 + SignedImmediate(word & 0x7ff, 11) * 2};
        }
        const unsigned condition = (word >> 8) & 15;
        if ((word & 0xfffff000) == 0xd000 && condition < Always) {
            return DirectBranch{2 + SignedImmediate(word & 0xff, 8) * 2, condition};
        }
        if ((word & 0xffffff07) == 0x4700) {
            const bool link = word & 0x80;
            const unsigned target = (word >> 3) & 15;
            if (target != ProgramCounter || !link) {
                return DirectBranch{.link = link, .exchange_register = target};
            }
        }
    } else {
        const unsigned condition = word >> 28;
        if ((word & 0x0e000000) == 0x0a000000) {
            const auto offset = 4 + SignedImmediate(word & 0xffffff, 24) * 4;
            const bool bit24 = word & 0x01000000;
            if (condition == 15) {
                return DirectBranch{offset + 2 * bit24, Always, true, {}, true};
            }
            return DirectBranch{offset, condition, bit24};
        }
        if ((word & 0x0fffffd0) == 0x012fff10 && condition <= Always) {
            const bool link = word & 0x20;
            const unsigned target = word & 15;
            if (target != ProgramCounter || !link) {
                return DirectBranch{.condition = condition, .link = link,
                                    .exchange_register = target};
            }
        }
    }
    return {};
}

// AAPCS64 leaves w1-w17 available to this leaf, with x0 pointing to State.
// w1-w15 retain guest r0-r14 through the block. x19 holds the original flags
// for logical instructions and is saved only when such an instruction is emitted.
constexpr unsigned OperandRegister = 16;
constexpr unsigned TempRegister = 17;
constexpr unsigned SavedFlagsRegister = 19;
constexpr unsigned LiteralBaseRegister = 20;
constexpr unsigned StickyQRegister = 24;
constexpr unsigned StoreBatchRegister = 25;
constexpr unsigned DirectPageRegister = 21;
constexpr unsigned Zero = 31;
constexpr auto PcOffset = offsetof(State, r) + ProgramCounter * sizeof(State::r[0]);
constexpr auto CpsrOffset = offsetof(State, cpsr);
constexpr auto FpscrOffset = offsetof(State, fpscr);
constexpr auto FpBankOffset = offsetof(State, s);
static_assert(FpBankOffset + 31 * sizeof(std::uint32_t) < 256);
static_assert(std::is_standard_layout_v<State> && PcOffset % 4 == 0 && CpsrOffset % 4 == 0);
static_assert(CpsrOffset / 4 < 4096 && PcOffset / 4 < 4096);
#if defined(__aarch64__)
static_assert(offsetof(DirectReadPage, data) == 0 && offsetof(DirectReadPage, base) == 8);
#endif

constexpr std::uint32_t RegisterOp(std::uint32_t opcode, unsigned rd, unsigned rn, unsigned rm) {
    return opcode | (rm << 16) | (rn << 5) | rd;
}

constexpr std::uint32_t Bitfield(std::uint32_t opcode, unsigned rd, unsigned rn,
                                 unsigned rotation, unsigned mask) {
    return opcode | (rotation << 16) | (mask << 10) | (rn << 5) | rd;
}

constexpr std::uint32_t LoadState(unsigned reg, unsigned offset) {
    return 0xb9400000 | ((offset / 4) << 10) | reg;
}

constexpr std::uint32_t StoreState(unsigned reg, unsigned offset) {
    return 0xb9000000 | ((offset / 4) << 10) | reg;
}

constexpr std::uint32_t ReadFlags(unsigned reg) {
    return 0xd53b4200 | reg;
}

constexpr std::uint32_t WriteFlags(unsigned reg) {
    return 0xd51b4200 | reg;
}

class Emitter {
public:
    void Emit(const DataInstruction& inst);
    void Emit(const Detail::VfpInstruction& inst);
    bool UsesVfp() const { return vfp_.used; }
    NativeBlock::VfpEffects VfpEffects() const { return vfp_; }
    void EmitPreparedLoad(unsigned destination, unsigned condition, unsigned index);
    void EmitDirectRead(const DirectReadInstruction& read, bool allow_alternate_page);
    void EmitThreadPointer(unsigned destination, unsigned condition);
    void EmitStackStore(unsigned registers, unsigned condition);
    std::vector<std::uint32_t> Finish(std::size_t instructions, bool thumb,
                                      std::optional<DirectBranch> branch, bool has_literals,
                                      std::optional<unsigned> loaded_pc);

private:
    void Add(std::uint32_t word) { body_.push_back(word); }

    unsigned GuestRegister(unsigned r) {
        registers_used_ |= 1u << r;
        return r + 1;
    }

    void Constant(unsigned rd, std::uint32_t value);
    void WithImmediate(unsigned rd, unsigned rn, std::int32_t value);
    unsigned EmitOperand(const Operand& rhs);
    unsigned EmitRegisterShift(const Operand& rhs, bool updates_carry);
    void EmitExtended(const DataInstruction& inst);
    void EmitExtend(const DataInstruction& inst, unsigned rd, unsigned rm);
    void EmitSelect(const DataInstruction& inst, unsigned rd, unsigned rm);
    void EmitLongMultiply(const DataInstruction& inst);
    void EmitHalfwordMultiply(const DataInstruction& inst);
    void EmitStickyQ();
    unsigned GuestOutput(unsigned reg);
    void SaveLogicalFlags(const Operand& rhs);
    void UpdateLogicalFlags(unsigned result);
    void PatchGuard(std::size_t position, unsigned condition);
    void PatchBranch(std::size_t position);
    void PatchZero(std::size_t position, unsigned reg);
    void EmitExchange(unsigned target, bool thumb, bool link);
    void EmitExchangeFromTemporary();
    void SyncFpStatus();
    void EmitFpArithmetic(const Detail::VfpInstruction& inst);

    std::vector<std::uint32_t> body_;
    std::vector<std::size_t> failure_guards_;
    bool uses_direct_reads_{};
    bool uses_stack_store_{};
    unsigned registers_used_{};
    unsigned registers_written_{};
    bool reads_flags_{};
    bool writes_flags_{};
    bool uses_saved_flags_{};
    bool writes_sticky_q_{};
    bool uses_host_fp_status_{};
    NativeBlock::VfpEffects vfp_;
};

void Emitter::Constant(unsigned rd, std::uint32_t value) {
    const auto lower = value & 0xffff;
    const auto upper = value >> 16;
    if (upper && !lower) {
        Add(0x52a00000 | (upper << 5) | rd); // MOVZ w, imm16, LSL #16
    } else {
        Add(0x52800000 | (lower << 5) | rd); // MOVZ w, imm16
        if (upper) {
            Add(0x72a00000 | (upper << 5) | rd); // MOVK w, imm16, LSL #16
        }
    }
}

void Emitter::WithImmediate(unsigned rd, unsigned rn, std::int32_t value) {
    const auto magnitude = static_cast<std::uint32_t>(value < 0 ? -value : value);
    const bool subtract = value < 0;
    if (magnitude <= 4095) {
        Add((subtract ? 0x51000000 : 0x11000000) | (magnitude << 10) | (rn << 5) | rd);
    } else {
        Constant(TempRegister, magnitude);
        Add(RegisterOp(subtract ? 0x4b000000 : 0x0b000000, rd, rn, TempRegister));
    }
}

unsigned Emitter::EmitOperand(const Operand& rhs) {
    if (rhs.immediate) {
        if (!rhs.constant) {
            return Zero;
        }
        Constant(OperandRegister, rhs.constant);
        return OperandRegister;
    }

    const unsigned rm = GuestRegister(rhs.reg);
    const unsigned amount = rhs.amount;
    switch (rhs.shift) {
    case Shift::Left:
        if (!amount) {
            return rm;
        }
        Add(Bitfield(0x53000000, OperandRegister, rm, 32 - amount, 31 - amount));
        break;
    case Shift::Right:
        if (!amount) {
            return Zero; // The ARM LSR #0 encoding represents LSR #32.
        }
        Add(Bitfield(0x53000000, OperandRegister, rm, amount, 31));
        break;
    case Shift::Arithmetic:
        Add(Bitfield(0x13000000, OperandRegister, rm, amount ? amount : 31, 31));
        break;
    case Shift::Rotate:
        if (amount) {
            Add(RegisterOp(0x2ac00000 | (amount << 10), OperandRegister, Zero, rm));
        } else {
            // RRX takes its high bit from the guest carry flag.
            reads_flags_ = true;
            Add(0x1a9f37f1); // CSET w17, CS
            Add(Bitfield(0x53000000, OperandRegister, rm, 1, 31));
            Add(RegisterOp(0x2a000000 | (31 << 10), OperandRegister, OperandRegister,
                           TempRegister));
        }
        break;
    }
    return OperandRegister;
}

unsigned Emitter::EmitRegisterShift(const Operand& rhs, bool updates_carry) {
    reads_flags_ = uses_saved_flags_ = true;
    const unsigned value = GuestRegister(rhs.reg);
    const unsigned amount = GuestRegister(rhs.amount_register);
    Add(ReadFlags(SavedFlagsRegister));
    Add(Bitfield(0x53000000, TempRegister, amount, 0, 7)); // UXTB
    const auto zero_amount = body_.size();
    Add(0);

    std::optional<std::size_t> excessive_amount;
    if (rhs.shift != Shift::Rotate) {
        Add(0x7100001f | (32 << 10) | (TempRegister << 5)); // CMP w17, #32
        excessive_amount = body_.size();
        Add(0);
    }

    unsigned carry_bit = 31;
    switch (rhs.shift) {
    case Shift::Left:
        // The 64-bit result holds the shifted-out bit directly above w16.
        Add(RegisterOp(0x9ac02000, OperandRegister, value, TempRegister));
        carry_bit = 32;
        break;
    case Shift::Right:
    case Shift::Arithmetic:
        // Move into the upper half so shifting right preserves an extra carry bit.
        Add(Bitfield(0xd3400000, OperandRegister, value, 32, 31));
        Add(RegisterOp(rhs.shift == Shift::Right ? 0x9ac02400 : 0x9ac02800,
                       OperandRegister, OperandRegister, TempRegister));
        break;
    case Shift::Rotate:
        Add(RegisterOp(0x1ac02c00, OperandRegister, value, TempRegister));
        break;
    }

    const auto set_carry = [this](unsigned bit) {
        Add(Bitfield(0xd3400000, TempRegister, OperandRegister, bit, bit));
        Add(Bitfield(0x33000000, SavedFlagsRegister, TempRegister, 3, 0));
    };
    if (updates_carry) {
        set_carry(carry_bit);
    }
    if (rhs.shift == Shift::Right || rhs.shift == Shift::Arithmetic) {
        Add(Bitfield(0xd3400000, OperandRegister, OperandRegister, 32, 63));
    }
    const auto shift_complete = body_.size();
    Add(0);

    if (excessive_amount) {
        PatchGuard(*excessive_amount, 9); // Branch for HI (unsigned count > 32).
        if (rhs.shift == Shift::Arithmetic) {
            Add(Bitfield(0x13000000, OperandRegister, value, 31, 31));
        } else {
            Constant(OperandRegister, 0);
        }
        if (updates_carry) {
            set_carry(0);
        }
        const auto excessive_complete = body_.size();
        Add(0);
        PatchZero(zero_amount, TempRegister);
        Add(RegisterOp(0x2a000000, OperandRegister, Zero, value));
        PatchBranch(excessive_complete);
    } else {
        PatchZero(zero_amount, TempRegister);
        Add(RegisterOp(0x2a000000, OperandRegister, Zero, value));
    }
    PatchBranch(shift_complete);
    if (!updates_carry) {
        // The ARM arithmetic operation may need the original carry (ADC/SBC).
        Add(WriteFlags(SavedFlagsRegister));
    }
    return OperandRegister;
}

void Emitter::SaveLogicalFlags(const Operand& rhs) {
    reads_flags_ = uses_saved_flags_ = true;
    Add(ReadFlags(SavedFlagsRegister));
    if (rhs.immediate) {
        if (!rhs.immediate_carry) {
            return;
        }
        Constant(TempRegister, rhs.constant >> 31);
    } else {
        unsigned bit = 0;
        switch (rhs.shift) {
        case Shift::Left:
            if (!rhs.amount) {
                return;
            }
            bit = 32 - rhs.amount;
            break;
        case Shift::Right:
        case Shift::Arithmetic:
            bit = rhs.amount ? rhs.amount - 1 : 31;
            break;
        case Shift::Rotate:
            bit = rhs.amount ? rhs.amount - 1 : 0;
            break;
        }
        Add(Bitfield(0x53000000, TempRegister, GuestRegister(rhs.reg), bit, bit));
    }
    // BFI flags, carry, #29, #1. This updates C while retaining V.
    Add(Bitfield(0x33000000, SavedFlagsRegister, TempRegister, 3, 0));
}

void Emitter::UpdateLogicalFlags(unsigned result) {
    Add(RegisterOp(0x6a000000, Zero, result, result)); // ANDS wzr, result, result
    Add(ReadFlags(TempRegister));
    // BFXIL preserves the new N/Z and recovers the original V and the shifter C.
    Add(Bitfield(0x33000000, TempRegister, SavedFlagsRegister, 0, 29));
    Add(WriteFlags(TempRegister));
}

void Emitter::PatchGuard(std::size_t position, unsigned condition) {
    if (condition < Always) {
        const auto offset = static_cast<std::uint32_t>(body_.size() - position);
        body_[position] = 0x54000000 | (offset << 5) | (condition ^ 1);
    }
}

void Emitter::PatchBranch(std::size_t position) {
    body_[position] = 0x14000000 | static_cast<std::uint32_t>(body_.size() - position);
}

void Emitter::PatchZero(std::size_t position, unsigned reg) {
    const auto offset = static_cast<std::uint32_t>(body_.size() - position);
    body_[position] = 0x34000000 | (offset << 5) | reg;
}

unsigned Emitter::GuestOutput(unsigned reg) {
    registers_written_ |= 1u << reg;
    return GuestRegister(reg);
}

void Emitter::EmitExtend(const DataInstruction& inst, unsigned rd, unsigned rm) {
    const auto field = inst.options < 4 ? 0x13000000u : 0x53000000u;
    if (inst.rhs.amount) {
        Add(RegisterOp(0x2ac00000 | (inst.rhs.amount << 10), OperandRegister, Zero, rm));
        rm = OperandRegister;
    }
    if (inst.op == Op::Extend) {
        const auto top = inst.options & 1 ? 15 : 7;
        const bool accumulate = inst.lhs != ProgramCounter;
        Add(Bitfield(field, accumulate ? OperandRegister : rd, rm, 0, top));
        if (accumulate) {
            Add(RegisterOp(0x0b000000, rd, GuestRegister(inst.lhs), OperandRegister));
        }
        return;
    }

    Add(Bitfield(field, TempRegister, rm, 16, 23));
    Add(Bitfield(field, OperandRegister, rm, 0, 7));
    if (inst.lhs != ProgramCounter) {
        const unsigned accumulator = GuestRegister(inst.lhs);
        Add(RegisterOp(0x0b000000, OperandRegister, OperandRegister, accumulator));
        Add(RegisterOp(0x0b400000 | (16 << 10), TempRegister, TempRegister, accumulator));
    }
    Add(Bitfield(0x33000000, OperandRegister, TempRegister, 16, 15)); // BFI high half.
    Add(RegisterOp(0x2a000000, rd, Zero, OperandRegister));
}

void Emitter::EmitSelect(const DataInstruction& inst, unsigned rd, unsigned rm) {
    // SEL selects each byte by the matching CPSR.GE bit.
    uses_saved_flags_ = true;
    const unsigned lhs = GuestRegister(inst.lhs);
    Add(LoadState(TempRegister, CpsrOffset));
    Add(RegisterOp(0x2a000000, OperandRegister, Zero, rm));
    for (unsigned offset = 0; offset < 32; offset += 8) {
        Add(0x36000000 | ((16 + offset / 8) << 19) | (3 << 5) | TempRegister);
        Add(Bitfield(0x53000000, SavedFlagsRegister, lhs, offset, offset + 7));
        Add(Bitfield(0x33000000, OperandRegister, SavedFlagsRegister, (32 - offset) & 31, 7));
    }
    Add(RegisterOp(0x2a000000, rd, Zero, OperandRegister));
}

void Emitter::EmitLongMultiply(const DataInstruction& inst) {
    const unsigned lo = GuestOutput(inst.destination);
    const unsigned hi = GuestOutput(inst.accumulator);
    const unsigned lhs = GuestRegister(inst.lhs);
    const unsigned rhs = GuestRegister(inst.rhs.reg);
    const bool accumulate = inst.options & 0x00200000;
    if (accumulate) {
        Add(RegisterOp(0xaa000000 | (32 << 10), TempRegister, lo, hi));
    }
    const auto multiply = inst.options & 0x00400000 ? 0x9b200000 : 0x9ba00000;
    Add(RegisterOp(multiply | ((accumulate ? TempRegister : Zero) << 10), OperandRegister,
                   lhs, rhs));
    Add(RegisterOp(0x2a000000, lo, Zero, OperandRegister));
    Add(Bitfield(0xd3400000, hi, OperandRegister, 32, 63));
    if (inst.sets_flags) {
        reads_flags_ = writes_flags_ = uses_saved_flags_ = true;
        Add(ReadFlags(SavedFlagsRegister));
        Add(RegisterOp(0xea000000, Zero, OperandRegister, OperandRegister)); // ANDS xzr.
        Add(ReadFlags(TempRegister));
        Add(Bitfield(0x33000000, TempRegister, SavedFlagsRegister, 0, 29));
        Add(WriteFlags(TempRegister));
    }
}

void Emitter::EmitStickyQ() {
    // Track overflow without using NZCV. Publish Q only on successful return,
    // since a later memory guard may reject this entire block.
    writes_sticky_q_ = true;
    Add(Bitfield(0x93400000, TempRegister, OperandRegister, 0, 31));
    Add(RegisterOp(0xca000000, TempRegister, OperandRegister, TempRegister));
    Add(0xb4000000 | (2 << 5) | TempRegister); // CBZ x17, skip the Q update.
    Constant(StickyQRegister, 1);
}

void Emitter::EmitHalfwordMultiply(const DataInstruction& inst) {
    const unsigned kind = (inst.options >> 21) & 3;
    const bool high_lhs = inst.options & 32;
    const bool high_rhs = inst.options & 64;
    const unsigned lhs = GuestRegister(inst.lhs);
    const unsigned rhs = GuestRegister(inst.rhs.reg);
    const auto half = [this](unsigned dst, unsigned src, bool high) {
        Add(Bitfield(0x13000000, dst, src, high ? 16 : 0, high ? 31 : 15));
    };
    half(TempRegister, rhs, high_rhs);
    if (kind == 1) {
        Add(RegisterOp(0x9b207c00, OperandRegister, lhs, TempRegister)); // SMULL.
        Add(Bitfield(0x93400000, OperandRegister, OperandRegister, 16, 63));
        if (!high_lhs) {
            Add(Bitfield(0x93400000, TempRegister, GuestRegister(inst.destination), 0, 31));
            Add(RegisterOp(0x8b000000, OperandRegister, OperandRegister, TempRegister));
        }
    } else {
        half(OperandRegister, lhs, high_lhs);
        unsigned accumulator = Zero;
        if (kind == 0 || kind == 2) {
            uses_saved_flags_ = true;
            accumulator = SavedFlagsRegister;
            const auto low = GuestRegister(inst.destination);
            if (kind == 0) {
                Add(Bitfield(0x93400000, accumulator, low, 0, 31));
            } else {
                Add(RegisterOp(0xaa000000 | (32 << 10), accumulator, low,
                               GuestRegister(inst.accumulator)));
            }
        }
        Add(RegisterOp(0x9b200000 | (accumulator << 10), OperandRegister, OperandRegister,
                       TempRegister));
    }
    if (kind == 2) {
        Add(RegisterOp(0x2a000000, GuestOutput(inst.destination), Zero, OperandRegister));
        Add(Bitfield(0xd3400000, GuestOutput(inst.accumulator), OperandRegister, 32, 63));
    } else {
        Add(RegisterOp(0x2a000000, GuestOutput(inst.accumulator), Zero, OperandRegister));
        if (kind == 0 || (kind == 1 && !high_lhs)) EmitStickyQ();
    }
}

void Emitter::EmitExtended(const DataInstruction& inst) {
    if (inst.op == Op::Hint) return;
    if (inst.op == Op::MultiplyLong) return EmitLongMultiply(inst);
    if (inst.op == Op::MultiplyHalfwords) return EmitHalfwordMultiply(inst);
    const unsigned rd = GuestOutput(inst.destination);
    const unsigned rm = GuestRegister(inst.rhs.reg);
    switch (inst.op) {
    case Op::CountLeadingZeros: Add(0x5ac01000 | (rm << 5) | rd); break;
    case Op::ReverseBytes: Add(0x5ac00800 | (rm << 5) | rd); break;
    case Op::ReverseHalfwords: Add(0x5ac00400 | (rm << 5) | rd); break;
    case Op::ReverseSignedHalfword:
        Add(0x5ac00400 | (rm << 5) | rd);
        Add(Bitfield(0x13000000, rd, rd, 0, 15));
        break;
    case Op::Extend:
    case Op::ExtendPair: EmitExtend(inst, rd, rm); break;
    case Op::Select: EmitSelect(inst, rd, rm); break;
    case Op::Pack: {
        const auto lhs = GuestRegister(inst.lhs);
        const auto shifted = EmitOperand(inst.rhs);
        const bool high_lhs = inst.rhs.shift == Shift::Arithmetic;
        Add(RegisterOp(0x2a000000, TempRegister, Zero, high_lhs ? lhs : shifted));
        Add(Bitfield(0x33000000, TempRegister, high_lhs ? shifted : lhs, 0, 15));
        Add(RegisterOp(0x2a000000, rd, Zero, TempRegister));
        break;
    }
    default: break;
    }
}

void Emitter::Emit(const DataInstruction& inst) {
    const auto guard = body_.size();
    if (inst.condition < Always) {
        reads_flags_ = true;
        Add(0); // Patched to the inverse condition once the body is emitted.
    }

    if (inst.op >= Op::Hint) {
        EmitExtended(inst);
        PatchGuard(guard, inst.condition);
        return;
    }

    const bool logical_flags = inst.sets_flags && IsLogical(inst.op);
    if (logical_flags && !inst.rhs.register_amount) {
        SaveLogicalFlags(inst.rhs);
    }
    const unsigned rhs = inst.rhs.register_amount ? EmitRegisterShift(inst.rhs, logical_flags)
                                                  : EmitOperand(inst.rhs);
    const unsigned lhs = UsesLhs(inst.op) ? GuestRegister(inst.lhs) : Zero;
    unsigned rd = logical_flags ? TempRegister : Zero;
    if (inst.destination != ProgramCounter) {
        rd = GuestRegister(inst.destination);
        registers_written_ |= 1u << inst.destination;
    }
    reads_flags_ |= ReadsCarry(inst.op);
    writes_flags_ |= inst.sets_flags;
    const auto arithmetic_flags = inst.sets_flags ? 0x20000000 : 0;

    switch (inst.op) {
    case Op::And: Add(RegisterOp(0x0a000000, rd, lhs, rhs)); break;
    case Op::Xor: Add(RegisterOp(0x4a000000, rd, lhs, rhs)); break;
    case Op::Sub: Add(RegisterOp(0x4b000000 | arithmetic_flags, rd, lhs, rhs)); break;
    case Op::ReverseSub: Add(RegisterOp(0x4b000000 | arithmetic_flags, rd, rhs, lhs)); break;
    case Op::Add: Add(RegisterOp(0x0b000000 | arithmetic_flags, rd, lhs, rhs)); break;
    case Op::AddCarry: Add(RegisterOp(0x1a000000 | arithmetic_flags, rd, lhs, rhs)); break;
    case Op::SubCarry: Add(RegisterOp(0x5a000000 | arithmetic_flags, rd, lhs, rhs)); break;
    case Op::ReverseSubCarry: Add(RegisterOp(0x5a000000 | arithmetic_flags, rd, rhs, lhs)); break;
    case Op::Or:
    case Op::Move: Add(RegisterOp(0x2a000000, rd, lhs, rhs)); break;
    case Op::BitClear: Add(RegisterOp(0x0a200000, rd, lhs, rhs)); break;
    case Op::MoveNot: Add(RegisterOp(0x2a200000, rd, Zero, rhs)); break;
    case Op::Multiply: Add(RegisterOp(0x1b007c00, rd, lhs, rhs)); break;
    case Op::MultiplyAdd:
        Add(RegisterOp(0x1b000000 | (GuestRegister(inst.accumulator) << 10), rd, lhs, rhs));
        break;
    default: break;
    }
    if (logical_flags) {
        UpdateLogicalFlags(rd);
    }
    PatchGuard(guard, inst.condition);
}

void Emitter::SyncFpStatus() {
    Add(0xd53b4420 | OperandRegister); // MRS x16, FPSR
    Constant(TempRegister, 0x9f); // Cumulative exception bits shared with VFPv2.
    Add(RegisterOp(0x0a000000, OperandRegister, OperandRegister, TempRegister));
    Add(LoadState(TempRegister, FpscrOffset));
    Add(RegisterOp(0x2a000000, TempRegister, TempRegister, OperandRegister));
    Add(StoreState(TempRegister, FpscrOffset));
}

void Emitter::EmitFpArithmetic(const Detail::VfpInstruction& inst) {
    using Detail::VfpOp;
    const bool compare = inst.op == VfpOp::Compare || inst.op == VfpOp::CompareZero;
    uses_host_fp_status_ = vfp_.status_written = true;
    vfp_.needs_scalar_mode |= !compare;
    const auto load = [this, dbl = inst.dbl](unsigned host, unsigned guest) {
        const auto offset = static_cast<unsigned>(FpBankOffset) + guest * 4;
        // The VFP word bank has four-byte alignment. LDUR supports D registers
        // even though their offset from State is not a multiple of eight.
        Add((dbl ? 0xfc400000u : 0xbc400000u) | (offset << 12) | host);
    };
    const auto emit = [this, precision = inst.dbl ? 1u << 22 : 0](
                          std::uint32_t op, unsigned rd, unsigned rn, unsigned rm = 0) {
        Add(RegisterOp(op | precision, rd, rn, rm));
    };

    if (compare) {
        uses_saved_flags_ = reads_flags_ = true;
        Add(ReadFlags(SavedFlagsRegister));
        load(0, inst.rn);
        const auto signal = inst.signal_quiet_nan ? 0x10u : 0;
        if (inst.op == VfpOp::CompareZero) {
            emit(0x1e202008 | signal, 0, 0); // FCMP/FCMPE with zero.
        } else {
            load(1, inst.rm);
            emit(0x1e202000 | signal, 0, 0, 1);
        }
        Add(ReadFlags(OperandRegister));
        Add(LoadState(TempRegister, FpscrOffset));
        Add(Bitfield(0x33000000, OperandRegister, TempRegister, 0, 27));
        Add(StoreState(OperandRegister, FpscrOffset));
        Add(WriteFlags(SavedFlagsRegister));
        return;
    }

    vfp_.registers_written = true;
    if (inst.op == VfpOp::Sqrt) {
        load(0, inst.rm);
        emit(0x1e21c000, 0, 0);
    } else {
        load(0, inst.rn);
        load(1, inst.rm);
        switch (inst.op) {
        case VfpOp::Add: emit(0x1e202800, 0, 0, 1); break;
        case VfpOp::Subtract: emit(0x1e203800, 0, 0, 1); break;
        case VfpOp::Divide: emit(0x1e201800, 0, 0, 1); break;
        default:
            emit(0x1e200800, 0, 0, 1);
            if (inst.op == VfpOp::MultiplyNeg || inst.op == VfpOp::MultiplySub ||
                inst.op == VfpOp::NegMultiplyAdd) {
                emit(0x1e214000, 0, 0);
            }
            if (inst.op != VfpOp::Multiply && inst.op != VfpOp::MultiplyNeg) {
                // VFPv2 multiply-accumulates round after both operations.
                load(1, inst.rd);
                if (inst.op == VfpOp::NegMultiplyAdd || inst.op == VfpOp::NegMultiplySub) {
                    emit(0x1e214000, 1, 1);
                }
                emit(0x1e202800, 0, 1, 0);
            }
            break;
        }
    }
    const auto offset = static_cast<unsigned>(FpBankOffset) + inst.rd * 4;
    Add((inst.dbl ? 0xfc000000u : 0xbc000000u) | (offset << 12));
}

void Emitter::Emit(const Detail::VfpInstruction& inst) {
    using Detail::VfpOp;
    vfp_.used = true;
    const auto guard = body_.size();
    if (inst.condition < Always) {
        reads_flags_ = true;
        Add(0);
    }
    const auto copy_word = [this](unsigned arm, unsigned fp, bool to_arm) {
        const auto host = GuestRegister(arm);
        const auto offset = static_cast<unsigned>(FpBankOffset) + fp * 4;
        if (to_arm) {
            registers_written_ |= 1u << arm;
            Add(LoadState(host, offset));
        } else {
            vfp_.registers_written = true;
            Add(StoreState(host, offset));
        }
    };

    switch (inst.op) {
    case VfpOp::ReadStatus:
        if (uses_host_fp_status_) SyncFpStatus();
        if (inst.rd == ProgramCounter) {
            writes_flags_ = true;
            Add(LoadState(TempRegister, FpscrOffset));
            Add(WriteFlags(TempRegister));
        } else {
            registers_written_ |= 1u << inst.rd;
            Add(LoadState(GuestRegister(inst.rd), FpscrOffset));
        }
        break;
    case VfpOp::ReadWord:
    case VfpOp::WriteWord:
        copy_word(inst.rd, inst.rn, inst.op == VfpOp::ReadWord);
        break;
    case VfpOp::ReadPair:
    case VfpOp::WritePair:
        copy_word(inst.rd, inst.rm, inst.op == VfpOp::ReadPair);
        copy_word(inst.rn, inst.rm + 1, inst.op == VfpOp::ReadPair);
        break;
    case VfpOp::Move:
    case VfpOp::Abs:
    case VfpOp::Neg: {
        vfp_.registers_written = vfp_.needs_scalar_mode = true;
        const auto src = static_cast<unsigned>(FpBankOffset) + inst.rm * 4;
        const auto dst = static_cast<unsigned>(FpBankOffset) + inst.rd * 4;
        if (inst.dbl) {
            Add(LoadState(OperandRegister, src));
            Add(StoreState(OperandRegister, dst));
        }
        const unsigned sign_word = inst.dbl ? 4 : 0;
        Add(LoadState(OperandRegister, src + sign_word));
        if (inst.op == VfpOp::Abs) {
            Add(Bitfield(0x53000000, OperandRegister, OperandRegister, 0, 30));
        } else if (inst.op == VfpOp::Neg) {
            Constant(TempRegister, 1u << 31);
            Add(RegisterOp(0x4a000000, OperandRegister, OperandRegister, TempRegister));
        }
        Add(StoreState(OperandRegister, dst + sign_word));
        break;
    }
    default:
        EmitFpArithmetic(inst);
        break;
    }
    PatchGuard(guard, inst.condition);
}

void Emitter::EmitPreparedLoad(unsigned destination, unsigned condition, unsigned index) {
    const auto guard = body_.size();
    if (condition < Always) {
        reads_flags_ = true;
        Add(0);
    }
    const unsigned rd = GuestRegister(destination);
    registers_written_ |= 1u << destination;
    Add(0xb9400000 | (index << 10) | (LiteralBaseRegister << 5) | rd);
    PatchGuard(guard, condition);
}

void Emitter::EmitDirectRead(const DirectReadInstruction& read, bool allow_alternate_page) {
    uses_direct_reads_ = true;
    const auto condition_guard = body_.size();
    if (read.condition < Always) {
        reads_flags_ = true;
        Add(0);
    }
    const auto rn = GuestRegister(read.base);
    const auto rd = GuestRegister(read.destination);
    registers_written_ |= 1u << read.destination;
    const auto original_offset = EmitOperand(read.offset);
    const auto arithmetic = read.subtract ? 0x4b000000 : 0x0b000000;
    if (read.postindex) {
        Add(RegisterOp(arithmetic, TempRegister, rn, original_offset));
        Add(RegisterOp(0x2a000000, OperandRegister, Zero, rn));
        Add(RegisterOp(0x2a000000, rn, Zero, TempRegister));
    } else {
        Add(RegisterOp(arithmetic, OperandRegister, rn, original_offset));
        if (read.writeback) Add(RegisterOp(0x2a000000, rn, Zero, OperandRegister));
    }
    if (read.writeback) registers_written_ |= 1u << read.base;

    const auto reject = [&](std::uint32_t branch) {
        failure_guards_.push_back(body_.size());
        Add(branch);
    };
    static_assert(std::is_standard_layout_v<DirectReadPage>);
    // Compare page and alignment with branches that preserve the guest's NZCV.
    const auto compare_page = [&](std::size_t offset) {
        Add(0xb9400000 | (static_cast<unsigned>(offset / 4) << 10) |
            (DirectPageRegister << 5) | TempRegister);
        Add(RegisterOp(0x4a000000, TempRegister, TempRegister, OperandRegister));
        Add(Bitfield(0x53000000, TempRegister, TempRegister, 12, 31));
    };
    const auto load_page = [&](std::size_t offset) {
        Add(0xf9400000 | (static_cast<unsigned>(offset / 8) << 10) |
            (DirectPageRegister << 5) | TempRegister);
    };
    const auto check_alignment = [&] {
        for (unsigned bit = 0; (1u << bit) < read.width; ++bit) {
            reject(0x37000000 | (bit << 19) | OperandRegister); // TBNZ address, bit, failure.
        }
    };
    compare_page(offsetof(DirectReadPage, base));
    if (allow_alternate_page) {
        const auto different_page = body_.size();
        Add(0);
        load_page(offsetof(DirectReadPage, data));
        const auto missing_page = body_.size();
        Add(0);
        const auto found_primary = body_.size();
        Add(0);
        body_[different_page] = 0x35000000 | (static_cast<unsigned>(body_.size() - different_page) << 5) |
                                TempRegister; // CBNZ w17, alternate.
        body_[missing_page] = 0xb4000000 | (static_cast<unsigned>(body_.size() - missing_page) << 5) |
                              TempRegister; // CBZ x17, alternate.
        compare_page(offsetof(DirectReadPage, alternate_base));
        reject(0x35000000 | TempRegister);
        load_page(offsetof(DirectReadPage, alternate_data));
        reject(0xb4000000 | TempRegister);
        PatchBranch(found_primary);
        check_alignment();
    } else {
        reject(0x35000000 | TempRegister); // CBNZ w17, failure.
        check_alignment();
        load_page(offsetof(DirectReadPage, data));
        reject(0xb4000000 | TempRegister); // CBZ x17, failure.
    }
    Add(Bitfield(0x53000000, OperandRegister, OperandRegister, 0, 11));
    auto load = read.width == 4 ? 0xb8704800 : read.width == 2 ? 0x78704800 : 0x38704800;
    if (read.sign_extend) load |= 0x00800000;
    Add(load | (TempRegister << 5) | rd); // LDR wD, [x17, w16, UXTW]
    PatchGuard(condition_guard, read.condition);
}

void Emitter::EmitStackStore(unsigned registers, unsigned condition) {
    static_assert(std::is_standard_layout_v<NativeStoreBatch>);
    uses_stack_store_ = true;
    const auto guard = body_.size();
    if (condition < Always) {
        reads_flags_ = true;
        Add(0);
    }
    const unsigned sp = GuestOutput(StackPointer);
    const auto count = static_cast<unsigned>(std::popcount(registers));
    const auto bytes = count * 4;
    // A 64-bit subtract distinguishes ARM address wrap from an ordinary push
    // without disturbing the guest's condition flags.
    Add(0xd1000000 | (bytes << 10) | (sp << 5) | OperandRegister);
    for (const auto branch : {0xb7f80000u, 0x37000000u, 0x37080000u}) {
        failure_guards_.push_back(body_.size());
        Add(branch | OperandRegister); // TBNZ w/x16, bit 63, 0 or 1.
    }
    const auto store = [this](unsigned src, std::size_t offset) {
        Add(0xb9000000 | (static_cast<unsigned>(offset / 4) << 10) |
            (StoreBatchRegister << 5) | src);
    };
    store(OperandRegister, offsetof(NativeStoreBatch, base));
    unsigned index = 0;
    for (unsigned reg = 0; reg < ProgramCounter; ++reg) {
        if (registers & (1u << reg)) {
            store(GuestRegister(reg), offsetof(NativeStoreBatch, values) + index++ * 4);
        }
    }
    Add(RegisterOp(0x2a000000, sp, Zero, OperandRegister));
    Constant(TempRegister, count);
    store(TempRegister, offsetof(NativeStoreBatch, count));
    if (condition < Always) {
        const auto done = body_.size();
        Add(0);
        PatchGuard(guard, condition);
        store(Zero, offsetof(NativeStoreBatch, count));
        PatchBranch(done);
    }
}

void Emitter::EmitThreadPointer(unsigned destination, unsigned condition) {
    const auto guard = body_.size();
    if (condition < Always) {
        reads_flags_ = true;
        Add(0);
    }
    const auto rd = GuestRegister(destination);
    registers_written_ |= 1u << destination;
    Add(LoadState(rd, offsetof(State, thread_pointer)));
    PatchGuard(guard, condition);
}

void Emitter::EmitExchange(unsigned target, bool thumb, bool link) {
    // w16 holds the address after the guest branch. Fetch the target before
    // writing LR so a BLX through LR uses the original value.
    if (target == ProgramCounter) {
        WithImmediate(TempRegister, OperandRegister, thumb ? 2 : 4);
    } else {
        Add(LoadState(TempRegister, target * 4));
    }
    if (link) {
        if (thumb) {
            Add(0x32000000 | (OperandRegister << 5) | OperandRegister); // ORR w16, w16, #1
        }
        Add(StoreState(OperandRegister, LinkRegister * 4));
    }
    EmitExchangeFromTemporary();
}

void Emitter::EmitExchangeFromTemporary() {
    Add(LoadState(OperandRegister, CpsrOffset));
    Add(Bitfield(0x33000000, OperandRegister, TempRegister, 27, 0)); // BFI CPSR.T
    Add(StoreState(OperandRegister, CpsrOffset));
    Add(RegisterOp(0x2a000000, OperandRegister, Zero, TempRegister));
    Add(Bitfield(0x33000000, OperandRegister, Zero, 0, 0)); // Clear bit 0 in either mode.
    Add(0x37000000 | (2 << 5) | TempRegister); // TBNZ target, #0, skip ARM alignment
    Add(Bitfield(0x33000000, OperandRegister, Zero, 0, 1));
}

std::vector<std::uint32_t> Emitter::Finish(std::size_t instructions, bool thumb,
                                           std::optional<DirectBranch> branch, bool has_literals,
                                           std::optional<unsigned> loaded_pc) {
    Add(LoadState(OperandRegister, PcOffset));
    WithImmediate(OperandRegister, OperandRegister,
                  static_cast<std::int32_t>(instructions) * (thumb ? 2 : 4));

    // Flush cached guest registers before a potential link writes the LR.
    for (unsigned reg = 0; reg < ProgramCounter; ++reg) {
        if (registers_written_ & (1u << reg)) {
            Add(StoreState(reg + 1, reg * 4));
        }
    }
    if (branch) {
        const auto guard = body_.size();
        if (branch->condition < Always) {
            reads_flags_ = true;
            Add(0);
        }
        if (branch->exchange_register) {
            EmitExchange(*branch->exchange_register, thumb, branch->link);
        } else {
            if (branch->link) {
                Add(StoreState(OperandRegister, LinkRegister * 4));
            }
            WithImmediate(OperandRegister, OperandRegister, branch->offset_from_next);
            if (branch->direct_thumb) {
                Add(LoadState(TempRegister, CpsrOffset));
                Add(0x32000000 | (27 << 16) | (TempRegister << 5) | TempRegister);
                Add(StoreState(TempRegister, CpsrOffset));
            }
        }
        PatchGuard(guard, branch->condition);
    }
    if (loaded_pc) {
        Add(0xb9400000 | (*loaded_pc << 10) | (LiteralBaseRegister << 5) | TempRegister);
        EmitExchangeFromTemporary();
    }
    Add(StoreState(OperandRegister, PcOffset));
    if (writes_flags_) {
        Add(ReadFlags(OperandRegister));
        Add(LoadState(TempRegister, CpsrOffset));
        Add(Bitfield(0x33000000, OperandRegister, TempRegister, 0, 27));
        Add(StoreState(OperandRegister, CpsrOffset));
    }
    if (writes_sticky_q_) {
        Add(LoadState(TempRegister, CpsrOffset));
        Add(RegisterOp(0x2a000000 | (27 << 10), TempRegister, TempRegister, StickyQRegister));
        Add(StoreState(TempRegister, CpsrOffset));
    }
    if (uses_host_fp_status_) {
        SyncFpStatus();
        Add(0xd51b4416); // MSR FPCR, x22
        Add(0xd51b4437); // MSR FPSR, x23
        Add(0xa8c15ff6); // LDP x22, x23, [sp], #16
    }
    const auto restore = [&] {
        if (uses_direct_reads_) Add(0xf84107f5); // LDR x21, [sp], #16
        if (has_literals) Add(0xf84107f4); // LDR x20, [sp], #16
        if (uses_saved_flags_) Add(0xf84107f3); // LDR x19, [sp], #16
        if (writes_sticky_q_) Add(0xf84107f8); // LDR x24, [sp], #16
        if (uses_stack_store_) Add(0xf84107f9); // LDR x25, [sp], #16
        Add(0xd65f03c0); // RET
    };
    Constant(0, 1);
    restore();
    if (!failure_guards_.empty()) {
        const auto failure = body_.size();
        for (const auto guard : failure_guards_) {
            const auto limit = (body_[guard] & 0x7f000000) == 0x37000000 ? 1u << 13 : 1u << 18;
            if (failure - guard >= limit) return {};
            body_[guard] |= static_cast<std::uint32_t>(failure - guard) << 5;
        }
        Constant(0, 0);
        restore();
    }

    std::vector<std::uint32_t> code;
    code.reserve(body_.size() + 20);
    code.push_back(0xd503245f); // BTI c, a hint on CPUs without branch target identification.
    if (uses_stack_store_) {
        code.push_back(0xf81f0ff9); // STR x25, [sp, #-16]!
        code.push_back(0xaa0303f9); // MOV x25, x3
    }
    if (writes_sticky_q_) {
        code.push_back(0xf81f0ff8); // STR x24, [sp, #-16]!
        code.push_back(RegisterOp(0x2a000000, StickyQRegister, Zero, Zero));
    }
    if (uses_saved_flags_) {
        code.push_back(0xf81f0ff3); // STR x19, [sp, #-16]!
    }
    if (has_literals) {
        code.push_back(0xf81f0ff4); // STR x20, [sp, #-16]!
        code.push_back(0xaa0103f4); // MOV x20, x1
    }
    if (uses_host_fp_status_) {
        code.push_back(0xa9bf5ff6); // STP x22, x23, [sp, #-16]!
        code.push_back(0xd53b4416); // MRS x22, FPCR
        code.push_back(0xd53b4437); // MRS x23, FPSR
        code.push_back(LoadState(OperandRegister, FpscrOffset));
        // Copy VFP rounding mode, flush-to-zero and default-NaN to FPCR.
        code.push_back(0x52a00000 | (0x03c0 << 5) | TempRegister);
        code.push_back(RegisterOp(0x0a000000, OperandRegister, OperandRegister, TempRegister));
        code.push_back(0xd51b4400 | OperandRegister); // MSR FPCR, x16
        code.push_back(0xd51b443f); // MSR FPSR, xzr
    }
    if (uses_direct_reads_) {
        code.push_back(0xf81f0ff5); // STR x21, [sp, #-16]!
        code.push_back(0xaa0203f5); // MOV x21, x2
    }
    for (unsigned reg = 0; reg < ProgramCounter; ++reg) {
        if (registers_used_ & (1u << reg)) {
            code.push_back(LoadState(reg + 1, reg * 4));
        }
    }
    if (reads_flags_ || writes_flags_) {
        code.push_back(LoadState(TempRegister, CpsrOffset));
        code.push_back(WriteFlags(TempRegister));
    }
    code.insert(code.end(), body_.begin(), body_.end());
    return code;
}

void Release(void* code, std::size_t bytes) {
#if RGDS_ARM11_EXECUTABLE_MAPPINGS
    if (code) {
        munmap(code, bytes);
    }
#else
    (void)code;
    (void)bytes;
#endif
}

} // namespace

bool NativeBlock::SupportsHost() {
#if RGDS_ARM11_EXECUTABLE_MAPPINGS
    return std::endian::native == std::endian::little;
#else
    return false;
#endif
}

bool NativeBlock::AllowsVfpState(const State& state) const {
    if (!UsesVfp()) return true;
    // FPEXC.EN must be enabled and deferred VFP exceptions belong to the CPU.
    if ((state.fpexc & 0xc0000000) != 0x40000000) return false;
    if (vfp_.needs_scalar_mode && (state.fpscr & 0x00370000)) return false;
    return !vfp_.status_written || (state.fpscr & 0x00009f00) == 0;
}

std::optional<NativeBlock> NativeBlock::Compile(std::span<const std::uint32_t> instructions,
                                                bool thumb, bool allow_pc_literal,
                                                bool allow_entry_read, bool allow_vfp,
                                                bool allow_direct_read, bool allow_stack_store,
                                                bool allow_alternate_page) {
    if (!SupportsHost()) {
        return {};
    }

    Emitter emitter;
    std::optional<DirectBranch> branch;
    std::optional<EntryRead> entry_read;
    std::optional<ReadHint> direct_read;
    std::optional<ReadHint> alternate_read;
    const auto note_read = [&](unsigned base, std::int32_t displacement) {
        const ReadHint hint{base, displacement};
        if (!direct_read) {
            direct_read = hint;
        } else if (allow_alternate_page && (base != direct_read->base || displacement != direct_read->displacement) &&
                   (!alternate_read || (alternate_read->base == direct_read->base && base != direct_read->base))) {
            // Prefer an independent base to adjacent words that often share the first page.
            alternate_read = hint;
        }
    };
    bool thread_pointer = false;
    bool stack_store = false;
    std::optional<unsigned> loaded_pc;
    std::vector<Literal> literals;
    std::size_t count = 0;
    for (const auto word : instructions.first(std::min<std::size_t>(instructions.size(), MaxInstructions))) {
        const auto decoded = thumb ? DecodeThumb(word) : DecodeArm(word);
        if (decoded) {
            emitter.Emit(*decoded);
            ++count;
            continue;
        }
        if (allow_vfp && !thumb) {
            if (const auto vfp = Detail::DecodeVfp(word)) {
                if (direct_read) break; // VFP may write its state before a later RAM guard fails.
                emitter.Emit(*vfp);
                ++count;
                continue;
            }
        }
        constexpr unsigned invalid_stack_registers = (1u << StackPointer) | (1u << ProgramCounter);
        const unsigned list = word & 0xffff;
        if (allow_stack_store && !thumb && word >> 28 <= Always &&
            (word & 0x0fff0000) == 0x092d0000 && list && !(list & invalid_stack_registers)) {
            if (emitter.UsesVfp()) break;
            emitter.EmitStackStore(list, word >> 28);
            stack_store = true;
            ++count;
            break;
        }
        if (allow_direct_read) {
            const auto destination = (word >> 12) & 15;
            if (!thumb && word >> 28 <= Always && destination != ProgramCounter &&
                (word & 0x0fff0fff) == 0x0e1d0f70) {
                emitter.EmitThreadPointer(destination, word >> 28);
                thread_pointer = true;
                ++count;
                continue;
            }
            if (const auto read = DecodeDirectRead(word, thumb)) {
                if (emitter.UsesVfp()) break;
                const auto offset = read->offset.immediate && !read->postindex ?
                    static_cast<std::int32_t>(read->offset.constant) : 0;
                note_read(read->base, read->subtract ? -offset : offset);
                emitter.EmitDirectRead(*read, allow_alternate_page);
                ++count;
                continue;
            }
            const auto read = thumb ? std::nullopt : DecodeEntryRead(word);
            if (read && read->register_list &&
                !(read->register_list & ((1u << ProgramCounter) | (1u << read->base)))) {
                if (emitter.UsesVfp()) break;
                auto displacement = read->displacement;
                for (unsigned reg = 0; reg < ProgramCounter; ++reg) {
                    if (!(read->register_list & (1u << reg))) continue;
                    note_read(read->base, displacement);
                    emitter.EmitDirectRead({reg, read->base, 4, read->condition,
                                            Immediate(static_cast<std::uint32_t>(std::abs(displacement))),
                                            false, displacement < 0}, allow_alternate_page);
                    displacement += 4;
                }
                if (read->writeback) {
                    const auto bytes = static_cast<unsigned>(std::popcount(read->register_list)) * 4;
                    emitter.Emit({read->decrement ? Op::Sub : Op::Add, read->base, read->base,
                                  Immediate(bytes), false, read->condition});
                }
                ++count;
                continue;
            }
        }
        if (allow_entry_read && !thumb && count == 0) {
            if (const auto read = DecodeEntryRead(word)) {
                // Run validates this first instruction's condition before reading RAM.
                unsigned accesses = 0;
                if (read->register_list) {
                    for (unsigned reg = 0; reg < ProgramCounter; ++reg) {
                        if (read->register_list & (1u << reg)) {
                            emitter.EmitPreparedLoad(reg, Always, accesses++);
                        }
                    }
                    if (read->register_list & (1u << ProgramCounter)) {
                        loaded_pc = accesses++;
                    }
                    if (read->writeback) {
                        emitter.Emit({read->decrement ? Op::Sub : Op::Add, read->base, read->base,
                                      Immediate(accesses * 4), false});
                    }
                } else if (read->destination == ProgramCounter) {
                    loaded_pc = accesses++;
                } else {
                    emitter.EmitPreparedLoad(read->destination, Always, accesses++);
                }
                entry_read = EntryRead{read->base, read->width, read->condition, read->displacement,
                                       accesses, read->register_list != 0, loaded_pc.has_value()};
                ++count;
                if (loaded_pc) {
                    break;
                }
                continue;
            }
        }
        if (allow_pc_literal) {
            if (const auto literal = DecodeLiteral(word, thumb)) {
                const unsigned width = thumb ? 2 : 4;
                emitter.EmitPreparedLoad(literal->destination, literal->condition,
                                         static_cast<unsigned>(literals.size()) +
                                             (entry_read ? entry_read->count : 0));
                literals.push_back({(static_cast<unsigned>(count) + 2) * width,
                                    literal->displacement});
                ++count;
                continue;
            }
        }
        branch = DecodeBranch(word, thumb);
        count += branch.has_value();
        break;
    }
    if (!count) {
        return {};
    }
    const auto words = emitter.Finish(count, thumb, branch, !literals.empty() || entry_read.has_value(), loaded_pc);
    if (words.empty()) return {};
#if RGDS_ARM11_EXECUTABLE_MAPPINGS
    const auto bytes = words.size() * sizeof(std::uint32_t);
    void* code = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (code == MAP_FAILED) {
        return {};
    }
    std::memcpy(code, words.data(), bytes);
    auto* first = static_cast<char*>(code);
    __builtin___clear_cache(first, first + bytes);
    if (mprotect(code, bytes, PROT_READ | PROT_EXEC) != 0) {
        Release(code, bytes);
        return {};
    }
    NativeBlock block{code, bytes, count, thumb, std::move(literals), entry_read, emitter.VfpEffects()};
    block.direct_read_ = direct_read;
    block.alternate_read_ = alternate_read;
    block.thread_pointer_ = thread_pointer;
    block.stack_store_ = stack_store;
    return block;
#else
    return {};
#endif
}

NativeBlock::NativeBlock(void* code, std::size_t code_bytes, std::size_t instruction_count, bool thumb,
                         std::vector<Literal> literals, std::optional<EntryRead> entry_read, VfpEffects vfp)
    : code_(code), code_bytes_(code_bytes), instruction_count_(instruction_count), thumb_(thumb),
      literals_(std::move(literals)), entry_read_(entry_read), vfp_(vfp) {}

NativeBlock::NativeBlock(NativeBlock&& other) noexcept
    : code_(std::exchange(other.code_, nullptr)),
      code_bytes_(std::exchange(other.code_bytes_, 0)),
      instruction_count_(std::exchange(other.instruction_count_, 0)), thumb_(other.thumb_),
      literals_(std::move(other.literals_)), entry_read_(other.entry_read_), vfp_(other.vfp_),
      direct_read_(other.direct_read_), alternate_read_(other.alternate_read_),
      thread_pointer_(other.thread_pointer_),
      stack_store_(other.stack_store_) {}

NativeBlock& NativeBlock::operator=(NativeBlock&& other) noexcept {
    if (this != &other) {
        Release(code_, code_bytes_);
        code_ = std::exchange(other.code_, nullptr);
        code_bytes_ = std::exchange(other.code_bytes_, 0);
        instruction_count_ = std::exchange(other.instruction_count_, 0);
        thumb_ = other.thumb_;
        literals_ = std::move(other.literals_);
        entry_read_ = other.entry_read_;
        vfp_ = other.vfp_;
        direct_read_ = other.direct_read_;
        alternate_read_ = other.alternate_read_;
        thread_pointer_ = other.thread_pointer_;
        stack_store_ = other.stack_store_;
    }
    return *this;
}

NativeBlock::~NativeBlock() {
    Release(code_, code_bytes_);
}

bool NativeBlock::Run(State& state) const {
    return Run(state, {}, {});
}

bool NativeBlock::Run(State& state, const Memory& literal_memory) const {
    return Run(state, literal_memory, {});
}

std::uint32_t NativeBlock::PredictReadAddress(const State& state) const {
    return direct_read_ ? state.r[direct_read_->base] +
                             static_cast<std::uint32_t>(direct_read_->displacement) : 0;
}

std::uint32_t NativeBlock::PredictAlternateReadAddress(const State& state) const {
    return alternate_read_ ? state.r[alternate_read_->base] +
                                static_cast<std::uint32_t>(alternate_read_->displacement) : 0;
}

bool NativeBlock::Run(State& state, const Memory& literal_memory, const Memory& entry_memory,
                      const DirectReadPage& direct_page, NativeStoreBatch* stores) const {
    if (!code_ || static_cast<bool>(state.cpsr & ThumbBit) != thumb_ || !AllowsVfpState(state)) {
        return false;
    }
    if (stack_store_ && (!stores || (state.cpsr & BigEndianBit))) {
        return false;
    }
    std::array<std::uint32_t, MaxPreparedReads> values;
    const bool has_loads = !literals_.empty() || entry_read_.has_value();
    if ((has_loads || direct_read_) && (state.cpsr & BigEndianBit)) {
        return false;
    }
    if (entry_read_) {
        const auto& read = *entry_read_;
        const auto start = static_cast<std::int64_t>(state.r[read.base]) + read.displacement;
        const auto address = static_cast<std::uint32_t>(start);
        if (!entry_memory.read || !ConditionPassed(read.condition, state.cpsr) ||
            (address & (read.width - 1)) || start < 0 ||
            start + read.count * read.width > (std::int64_t{1} << 32)) {
            return false;
        }
        for (unsigned i = 0; i < read.count; ++i) {
            if (!entry_memory.read(entry_memory.context, address + i * read.width, read.width, values[i])) {
                return false;
            }
        }
        if (read.width == 1) {
            values[0] &= 0xff;
        }
        if (read.loads_pc && (values[read.count - 1] & 3u) == 2u) {
            return false;
        }
    }
    if (!literals_.empty()) {
        if (!literal_memory.read) {
            return false;
        }
        const auto entry = state.r[ProgramCounter];
        const auto base = entry_read_ ? entry_read_->count : 0;
        for (std::size_t i = 0; i < literals_.size(); ++i) {
            const auto& literal = literals_[i];
            const auto nominal_pc = entry + literal.pc_offset;
            const auto pc = thumb_ ? nominal_pc & ~3u : nominal_pc;
            const auto address = pc + static_cast<std::uint32_t>(literal.displacement);
            if ((address & 3) || ((address ^ entry) & CodePageMask) ||
                !literal_memory.read(literal_memory.context, address, 4, values[base + i])) {
                return false;
            }
        }
    }

    using Entry = bool (*)(State*, const std::uint32_t*, const DirectReadPage*, NativeStoreBatch*);
    return reinterpret_cast<Entry>(code_)(&state, has_loads ? values.data() : nullptr,
                                         &direct_page, stores);
}

} // namespace RgdsArm11
