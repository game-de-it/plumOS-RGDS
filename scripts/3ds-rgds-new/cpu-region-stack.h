// SPDX-License-Identifier: 0BSD
#pragma once

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <optional>
#include <string_view>

#include "dynarmic/frontend/A32/a32_types.h"
#include "dynarmic/ir/acc_type.h"
#include "dynarmic/ir/basic_block.h"
#include "dynarmic/ir/opcodes.h"

namespace Dynarmic::Backend::Arm64::RgdsStack {

constexpr s32 MaxDisplacement = 256;

struct ReadSpan {
    s32 first = 0;
    s32 end = 0;
    u32 alignment = 1;
    bool reads_stack = false;
    bool writes_sp = false;
};

inline bool Requested() {
    static const bool enabled = [] {
        const auto* value = std::getenv("RGDS_CPU_REGION_STACK");
        return value && std::string_view{value} == "1";
    }();
    return enabled;
}

inline u32 ReadSize(IR::Opcode opcode) {
    switch (opcode) {
    case IR::Opcode::A32ReadMemory8: return 1;
    case IR::Opcode::A32ReadMemory16: return 2;
    case IR::Opcode::A32ReadMemory32: return 4;
    case IR::Opcode::A32ReadMemory64: return 8;
    default: return 0;
    }
}

inline std::optional<s32> Offset(IR::Value address, unsigned depth = 0) {
    if (address.IsImmediate() || depth == 4) {
        return std::nullopt;
    }
    const auto& instruction = *address.GetInstRecursive();
    const auto opcode = instruction.GetOpcode();
    if (opcode == IR::Opcode::A32GetRegister && instruction.GetArg(0).GetA32RegRef() == A32::Reg::SP) {
        return 0;
    }
    if (opcode != IR::Opcode::Add32 && opcode != IR::Opcode::Sub32) {
        return std::nullopt;
    }
    const bool subtract = opcode == IR::Opcode::Sub32;
    const auto carry = instruction.GetArg(2);
    if (!carry.IsUnsignedImmediate(subtract ? 1 : 0)) {
        return std::nullopt;
    }
    auto base = instruction.GetArg(0);
    auto displacement = instruction.GetArg(1);
    if (!subtract && base.IsImmediate()) {
        std::swap(base, displacement);
    }
    if (!displacement.IsImmediate()) {
        return std::nullopt;
    }
    const auto offset = Offset(base, depth + 1);
    if (!offset) {
        return std::nullopt;
    }
    const auto delta = static_cast<s64>(std::bit_cast<s32>(displacement.GetU32()));
    const auto result = *offset + (subtract ? -delta : delta);
    if (result < -MaxDisplacement || result > MaxDisplacement) {
        return std::nullopt;
    }
    return static_cast<s32>(result);
}

inline std::optional<ReadSpan> Inspect(const IR::Block& block) {
    ReadSpan span;
    for (const auto& inst : block) {
        if (inst.GetOpcode() == IR::Opcode::A32SetRegister && inst.GetArg(0).GetA32RegRef() == A32::Reg::SP) {
            span.writes_sp = true;
        }
        const u32 width = ReadSize(inst.GetOpcode());
        if (!width) {
            continue;
        }
        if (inst.GetArg(2).GetAccType() != IR::AccType::NORMAL) {
            return std::nullopt;
        }
        const auto offset = Offset(inst.GetArg(1));
        if (!offset || *offset % static_cast<s32>(width)) {
            return std::nullopt;
        }
        span.reads_stack = true;
        span.first = std::min(span.first, *offset);
        span.end = std::max(span.end, *offset + static_cast<s32>(width));
        span.alignment = std::max(span.alignment, width);
    }
    if (span.reads_stack && span.writes_sp) {
        return std::nullopt;
    }
    return span;
}

inline void Relativize(IR::Block& block) {
    for (auto& inst : block) {
        if (ReadSize(inst.GetOpcode())) {
            const s32 offset = *Offset(inst.GetArg(1));
            inst.SetArg(1, IR::Value{std::bit_cast<u32>(offset)});
        }
    }
}

}  // namespace Dynarmic::Backend::Arm64::RgdsStack
