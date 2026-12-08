#include "exceptions.h"

#include <algorithm>
#include <optional>

namespace RgdsArm11 {
namespace {

constexpr std::uint32_t ModeMask = 0x1f;
constexpr std::uint32_t Thumb = 1u << 5;
constexpr std::uint32_t MaskFiq = 1u << 6;
constexpr std::uint32_t MaskIrq = 1u << 7;
constexpr std::uint32_t MaskAsyncAbort = 1u << 8;
constexpr std::uint32_t Endian = 1u << 9;
constexpr std::uint32_t Jazelle = 1u << 24;

std::optional<unsigned> Bank(std::uint32_t psr) {
    switch (psr & ModeMask) {
    case 0x10:
    case 0x1f: return 0;
    case 0x11: return 1;
    case 0x12: return 2;
    case 0x13: return 3;
    case 0x17: return 4;
    case 0x1b: return 5;
    default: return std::nullopt;
    }
}

void SwitchBank(State& state, BankedRegisters& registers, unsigned from, unsigned to) {
    if (from == to) {
        return;
    }
    if (from == 1 || to == 1) {
        auto& old_high = from == 1 ? registers.fiq_high : registers.user_high;
        const auto& new_high = to == 1 ? registers.fiq_high : registers.user_high;
        std::copy_n(state.r + 8, old_high.size(), old_high.begin());
        std::ranges::copy(new_high, state.r + 8);
    }
    registers.sp_lr[from] = {state.r[13], state.r[14]};
    state.r[13] = registers.sp_lr[to][0];
    state.r[14] = registers.sp_lr[to][1];
}

struct Vector {
    std::uint32_t mode, offset, link_delta, extra_masks;
};

std::optional<Vector> Lookup(Exception kind, std::uint32_t cpsr) {
    const auto width = (cpsr & Thumb) ? 2u : 4u;
    switch (kind) {
    case Exception::Undefined: return Vector{0x1b, 0x04, width, 0};
    case Exception::Supervisor: return Vector{0x13, 0x08, width, 0};
    case Exception::PrefetchAbort: return Vector{0x17, 0x0c, 4, MaskAsyncAbort};
    case Exception::DataAbort: return Vector{0x17, 0x10, 8, MaskAsyncAbort};
    case Exception::Irq: return Vector{0x12, 0x18, 4, MaskAsyncAbort};
    case Exception::Fiq: return Vector{0x11, 0x1c, 4, MaskAsyncAbort | MaskFiq};
    }
    return std::nullopt;
}

} // namespace

bool EnterException(State& state, BankedRegisters& registers, Exception kind,
                    ExceptionControl control) {
    const auto vector = Lookup(kind, state.cpsr);
    const auto from = Bank(state.cpsr);
    if (!from || !vector || (state.cpsr & Jazelle) ||
        (kind == Exception::Irq && (state.cpsr & MaskIrq)) ||
        (kind == Exception::Fiq && (state.cpsr & MaskFiq))) {
        return false;
    }
    const auto to = *Bank(vector->mode);
    SwitchBank(state, registers, *from, to);
    registers.spsr[to] = state.cpsr;
    state.r[14] = state.r[15] + vector->link_delta;
    const auto new_endian = control.big_endian_on_entry ? Endian : 0;
    state.cpsr = (state.cpsr & ~(ModeMask | Thumb | Jazelle | Endian)) |
                 vector->mode | MaskIrq | vector->extra_masks | new_endian;
    state.r[15] = (control.high_vectors ? 0xffff0000u : 0) + vector->offset;
    return true;
}

bool ReturnFromException(State& state, BankedRegisters& registers, std::uint32_t address) {
    const auto from = Bank(state.cpsr);
    if (!from || *from == 0) {
        return false;
    }
    const auto restored = registers.spsr[*from];
    const auto to = Bank(restored);
    if (!to || (restored & Jazelle)) {
        return false;
    }
    SwitchBank(state, registers, *from, *to);
    state.cpsr = restored;
    state.r[15] = address & ((restored & Thumb) ? ~1u : ~3u);
    return true;
}

} // namespace RgdsArm11
