#include "exclusive.h"

#include <bit>
#include <stdexcept>
#include <utility>

namespace RgdsArm11 {
namespace {

bool Passed(std::uint32_t psr, unsigned cond) {
    const bool n = psr & 0x80000000;
    const bool z = psr & 0x40000000;
    const bool c = psr & 0x20000000;
    const bool v = psr & 0x10000000;
    const bool lookup[] = {z, c, n, v, c && !z, n == v, !z && n == v, true};
    return lookup[cond / 2] != static_cast<bool>(cond & 1);
}

} // namespace

StepResult StepExclusive(State& state, const ExclusiveAccess& access, std::uint32_t instruction) {
    if (state.cpsr & (0x20 | 0x200)) {
        return StepResult::Unsupported;
    }
    if (instruction == 0xf57ff01f && access.clear) {
        access.clear(access.context);
        state.r[15] += 4;
        return StepResult::Executed;
    }

    const auto cond = instruction >> 28;
    const auto op = (instruction >> 20) & 15;
    if (cond == 15 || op < 8 || (instruction & 0x0f000ff0) != 0x01000f90) {
        return StepResult::Unsupported;
    }
    if (!Passed(state.cpsr, cond)) {
        state.r[15] += 4;
        return StepResult::Executed;
    }
    constexpr unsigned sizes[] = {4, 8, 1, 2};
    const auto size = sizes[(op - 8) / 2];
    const auto rn = (instruction >> 16) & 15;
    const auto rd = (instruction >> 12) & 15;
    const auto rm = instruction & 15;
    const bool loading = op & 1;
    const auto transfer = loading ? rd : rm;
    if (rn == 15 || rd == 15 || transfer == 15 ||
        (size == 8 && ((transfer & 1) || transfer >= 14)) ||
        (loading && rm != 15) || (!loading && (rd == rn || rd == rm ||
         (size == 8 && rd == rm + 1)))) {
        return StepResult::Unsupported;
    }
    const auto address = state.r[rn];
    if (address & (size - 1)) {
        return StepResult::Unsupported;
    }
    if (loading) {
        if (!access.load) {
            return StepResult::Unsupported;
        }
        std::uint64_t data{};
        if (!access.load(access.context, address, size, data)) {
            return StepResult::MemoryFault;
        }
        const auto mask = size == 1 ? 0xffu : size == 2 ? 0xffffu : 0xffffffffu;
        state.r[rd] = static_cast<std::uint32_t>(data) & mask;
        if (size == 8) {
            state.r[rd + 1] = static_cast<std::uint32_t>(data >> 32);
        }
    } else {
        if (!access.store) {
            return StepResult::Unsupported;
        }
        const auto mask = size == 1 ? 0xffu : size == 2 ? 0xffffu : 0xffffffffu;
        std::uint64_t data = state.r[rm] & mask;
        if (size == 8) {
            data |= std::uint64_t{state.r[rm + 1]} << 32;
        }
        const auto result = access.store(access.context, address, size, data);
        if (result == StoreExclusive::Fault) {
            return StepResult::MemoryFault;
        }
        state.r[rd] = result == StoreExclusive::Stored ? 0 : 1;
    }
    state.r[15] += 4;
    return StepResult::Executed;
}

Reservations::Reservations(unsigned granule) : granule_{granule} {
    if (!std::has_single_bit(granule)) {
        throw std::invalid_argument("reservation granule must be a power of two");
    }
}

void Reservations::Mark(std::size_t core, std::uint32_t address, unsigned bytes) {
    slots_.at(core) = {address, bytes};
}

bool Reservations::Consume(std::size_t core, std::uint32_t address, unsigned bytes) {
    const auto mark = std::exchange(slots_.at(core), {});
    return mark.bytes != 0 && mark.address == address && mark.bytes == bytes;
}

void Reservations::Invalidate(std::uint32_t address, unsigned bytes) {
    if (bytes == 0) {
        return;
    }
    const auto end = std::uint64_t{address} + bytes;
    for (auto& slot : slots_) {
        if (slot.bytes == 0) {
            continue;
        }
        const auto start = slot.address & ~(granule_ - 1);
        const auto last = (std::uint64_t{slot.address} + slot.bytes - 1) &
                          ~std::uint64_t{granule_ - 1};
        if (address < last + granule_ && start < end) {
            slot = {};
        }
    }
}

void Reservations::Clear(std::size_t core) {
    slots_.at(core) = {};
}

} // namespace RgdsArm11
