// SPDX-License-Identifier: 0BSD
#pragma once

#include <algorithm>
#include <array>
#include <memory>
#include <unordered_map>

#include "dynarmic/frontend/A32/a32_location_descriptor.h"
#include "dynarmic/frontend/A32/a32_types.h"
#include "dynarmic/frontend/A32/translate/a32_translate.h"
#include "dynarmic/interface/A32/config.h"
#include "dynarmic/ir/basic_block.h"
#include "dynarmic/ir/opcodes.h"
#include "dynarmic/ir/opt/passes.h"

namespace Dynarmic::Backend::Arm64::RgdsRegion {

using IR::Block;
using IR::LocationDescriptor;
using IR::Opcode;
using IR::Terminal;

constexpr size_t MaxBlocks = 4;
constexpr size_t MaxCycles = 128;
constexpr size_t MaxIrInstructions = 192;
constexpr u32 GuestPageMask = ~u32{0xfff};
constexpr u64 DescriptorStateMask = 0xffffffff00000000ULL;

inline bool Allowed(const IR::Inst& instruction) {
    switch (instruction.GetOpcode()) {
    case Opcode::A32GetRegister:
    case Opcode::A32SetRegister:
        // A32 PC reads should have been lowered to constants. PC writes must
        // be performed by the ordinary terminal at the execution boundary.
        return instruction.GetArg(0).GetA32RegRef() != A32::Reg::PC;
    case Opcode::Void:
    case Opcode::Identity:
    case Opcode::PushRSB:
    case Opcode::A32GetCFlag:
    case Opcode::A32SetCpsrNZCV:
    case Opcode::A32SetCpsrNZCVRaw:
    case Opcode::A32SetCpsrNZ:
    case Opcode::A32SetCpsrNZC:
    case Opcode::GetCarryFromOp:
    case Opcode::GetOverflowFromOp:
    case Opcode::GetNZCVFromOp:
    case Opcode::GetNZFromOp:
    case Opcode::GetUpperFromOp:
    case Opcode::GetLowerFromOp:
    case Opcode::GetCFlagFromNZCV:
    case Opcode::NZCVFromPackedFlags:
    case Opcode::Pack2x32To1x64:
    case Opcode::LeastSignificantWord:
    case Opcode::LeastSignificantHalf:
    case Opcode::LeastSignificantByte:
    case Opcode::MostSignificantWord:
    case Opcode::MostSignificantBit:
    case Opcode::IsZero32:
    case Opcode::IsZero64:
    case Opcode::TestBit:
    case Opcode::LogicalShiftLeft32:
    case Opcode::LogicalShiftLeft64:
    case Opcode::LogicalShiftRight32:
    case Opcode::LogicalShiftRight64:
    case Opcode::ArithmeticShiftRight32:
    case Opcode::ArithmeticShiftRight64:
    case Opcode::RotateRight32:
    case Opcode::RotateRight64:
    case Opcode::RotateRightExtended:
    case Opcode::Add32:
    case Opcode::Add64:
    case Opcode::Sub32:
    case Opcode::Sub64:
    case Opcode::Mul32:
    case Opcode::Mul64:
    case Opcode::And32:
    case Opcode::And64:
    case Opcode::AndNot32:
    case Opcode::AndNot64:
    case Opcode::Eor32:
    case Opcode::Eor64:
    case Opcode::Or32:
    case Opcode::Or64:
    case Opcode::Not32:
    case Opcode::Not64:
    case Opcode::SignExtendByteToWord:
    case Opcode::SignExtendHalfToWord:
    case Opcode::SignExtendByteToLong:
    case Opcode::SignExtendHalfToLong:
    case Opcode::SignExtendWordToLong:
    case Opcode::ZeroExtendByteToWord:
    case Opcode::ZeroExtendHalfToWord:
    case Opcode::ZeroExtendByteToLong:
    case Opcode::ZeroExtendHalfToLong:
    case Opcode::ZeroExtendWordToLong:
    case Opcode::ByteReverseWord:
    case Opcode::ByteReverseHalf:
    case Opcode::ByteReverseDual:
    case Opcode::CountLeadingZeros32:
    case Opcode::CountLeadingZeros64:
    case Opcode::ExtractRegister32:
    case Opcode::ExtractRegister64:
    case Opcode::ReplicateBit32:
    case Opcode::ReplicateBit64:
        return true;
    default:
        return false;
    }
}

inline std::optional<LocationDescriptor> DirectTarget(const Terminal& terminal) {
    if (const auto* link = boost::get<IR::Term::LinkBlock>(&terminal)) {
        return link->next;
    }
    if (const auto* link = boost::get<IR::Term::LinkBlockFast>(&terminal)) {
        return link->next;
    }
    return std::nullopt;
}

inline bool AllowedTerminal(const Terminal& terminal) {
    if (DirectTarget(terminal)) {
        return true;
    }
    if (const auto* branch = boost::get<IR::Term::If>(&terminal)) {
        return DirectTarget(branch->then_) && DirectTarget(branch->else_);
    }
    return false;
}

inline bool AllowedBlock(const Block& block, u32 page) {
    const auto start = A32::LocationDescriptor{block.Location()};
    const auto end = A32::LocationDescriptor{block.EndLocation()};
    return !start.SingleStepping() && start.IT().Value() == 0 &&
           block.GetCondition() == IR::Cond::AL && !block.HasConditionFailedLocation() &&
           start.PC() < end.PC() && ((end.PC() - 1) & GuestPageMask) == page &&
           ((block.Location().Value() ^ block.EndLocation().Value()) & DescriptorStateMask) == 0 &&
           block.CycleCount() > 0 && block.CycleCount() <= MaxCycles &&
           block.size() <= MaxIrInstructions && std::all_of(block.begin(), block.end(), Allowed) &&
           AllowedTerminal(block.GetTerminal());
}

class CodeWindow final : public A32::TranslateCallbacks {
public:
    CodeWindow(A32::TranslateCallbacks& callbacks, u32 start_pc)
            : callbacks(callbacks), start_word(start_pc & ~u32{3}) {}

    std::optional<u32> MemoryReadCode(u32 address) override {
        if (!Contains(address)) {
            return std::nullopt;
        }
        return callbacks.MemoryReadCode(address);
    }

    bool PreCodeReadHook(bool thumb, u32 pc, A32::IREmitter& emitter) override {
        // For an out-of-window read let the translator consume the nullopt
        // result. That block will contain an exception and be ineligible.
        return !Contains(pc & ~u32{3}) || callbacks.PreCodeReadHook(thumb, pc, emitter);
    }

    void PreCodeTranslationHook(bool thumb, u32 pc, A32::IREmitter& emitter) override {
        callbacks.PreCodeTranslationHook(thumb, pc, emitter);
    }

    u64 GetTicksForCode(bool thumb, u32 pc, u32 instruction) override {
        return callbacks.GetTicksForCode(thumb, pc, instruction);
    }

private:
    bool Contains(u32 address) const {
        return (address & GuestPageMask) == (start_word & GuestPageMask) &&
               address >= start_word && address - start_word < MaxCycles * 4;
    }

    A32::TranslateCallbacks& callbacks;
    const u32 start_word;
};

inline Block Translate(LocationDescriptor descriptor, const A32::UserConfig& conf) {
    const auto start = A32::LocationDescriptor{descriptor};
    CodeWindow window{*conf.callbacks, start.PC()};
    return A32::Translate(start, &window,
                          {conf.arch_version, conf.define_unpredictable_behaviour, conf.hook_hint_instructions});
}

inline void AppendBlock(Block& region, const Block& next) {
    std::unordered_map<const IR::Inst*, IR::Inst*> replacements;
    replacements.reserve(next.size());
    for (const auto& instruction : next) {
        std::array<IR::Value, IR::max_arg_count> args{};
        for (size_t i = 0; i < instruction.NumArgs(); ++i) {
            const auto argument = instruction.GetArg(i);
            const bool is_reference = argument.IsIdentity() || !argument.IsImmediate();
            args[i] = is_reference ? IR::Value{replacements.at(argument.GetInst())} : argument;
        }
        Block::iterator inserted;
        switch (instruction.NumArgs()) {
        case 0:
            inserted = region.PrependNewInst(region.end(), instruction.GetOpcode(), {});
            break;
        case 1:
            inserted = region.PrependNewInst(region.end(), instruction.GetOpcode(), {args[0]});
            break;
        case 2:
            inserted = region.PrependNewInst(region.end(), instruction.GetOpcode(), {args[0], args[1]});
            break;
        case 3:
            inserted = region.PrependNewInst(region.end(), instruction.GetOpcode(), {args[0], args[1], args[2]});
            break;
        default:
            inserted = region.PrependNewInst(region.end(), instruction.GetOpcode(), {args[0], args[1], args[2], args[3]});
            break;
        }
        replacements.emplace(&instruction, &*inserted);
    }
    region.SetEndLocation(next.EndLocation());
    region.ReplaceTerminal(next.GetTerminal());
    region.CycleCount() += next.CycleCount();
}

inline std::unique_ptr<Block> Build(const Block& ordinary, const void* config, size_t& blocks) {
    const auto& conf = *static_cast<const A32::UserConfig*>(config);
    const auto start = A32::LocationDescriptor{ordinary.Location()};
    const u32 page = start.PC() & GuestPageMask;
    if (conf.page_table && !(*conf.page_table)[page >> A32::UserConfig::PAGE_BITS]) {
        return nullptr;
    }
    if (!AllowedBlock(ordinary, page) || !DirectTarget(ordinary.GetTerminal())) {
        return nullptr;
    }

    // Rebuild from unoptimized IR so the existing state passes operate once
    // over all original instructions and can see dependencies between blocks.
    auto region = std::make_unique<Block>(Translate(ordinary.Location(), conf));
    if (!AllowedBlock(*region, page)) {
        return nullptr;
    }
    blocks = 1;
    while (blocks < MaxBlocks) {
        const auto target = DirectTarget(region->GetTerminal());
        if (!target) {
            break;
        }
        const auto next_start = A32::LocationDescriptor{*target};
        const auto end = A32::LocationDescriptor{region->EndLocation()};
        if (next_start.PC() < end.PC() || (next_start.PC() & GuestPageMask) != page ||
            ((target->Value() ^ region->Location().Value()) & DescriptorStateMask) != 0) {
            break;
        }
        const auto next = Translate(*target, conf);
        if (!AllowedBlock(next, page) || next.CycleCount() > MaxCycles - region->CycleCount() ||
            next.size() > MaxIrInstructions - region->size()) {
            break;
        }
        AppendBlock(*region, next);
        ++blocks;
    }
    if (blocks == 1) {
        return nullptr;
    }

    Optimization::PolyfillPass(*region, {});
    Optimization::NamingPass(*region);
    Optimization::A32GetSetElimination(*region, {.convert_nzc_to_nz = true});
    Optimization::DeadCodeElimination(*region);
    if (conf.HasOptimization(OptimizationFlag::ConstProp)) {
        Optimization::ConstantPropagation(*region);
        Optimization::DeadCodeElimination(*region);
    }
    Optimization::IdentityRemovalPass(*region);
    Optimization::VerificationPass(*region);
    return region;
}

}  // namespace Dynarmic::Backend::Arm64::RgdsRegion
