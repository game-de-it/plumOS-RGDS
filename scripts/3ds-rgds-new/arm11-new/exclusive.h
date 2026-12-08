#pragma once

#include "cpu.h"

#include <array>
#include <cstddef>

namespace RgdsArm11 {

enum class StoreExclusive { Stored, LostReservation, Fault };

// Atomically translate, access and update the reservation inside the bus.
// Implementations must serialize these callbacks with ordinary bus writes.
struct ExclusiveAccess {
    void* context{};
    bool (*load)(void*, std::uint32_t address, unsigned bytes, std::uint64_t& value){};
    StoreExclusive (*store)(void*, std::uint32_t address, unsigned bytes, std::uint64_t value){};
    void (*clear)(void*){};
};

StepResult StepExclusive(State&, const ExclusiveAccess&, std::uint32_t instruction);

// The bus invokes this monitor on physical addresses while it owns its memory
// lock. The reservation granule is supplied by the platform memory model.
class Reservations {
public:
    explicit Reservations(unsigned granule);
    void Mark(std::size_t core, std::uint32_t address, unsigned bytes);
    bool Consume(std::size_t core, std::uint32_t address, unsigned bytes);
    void Invalidate(std::uint32_t address, unsigned bytes);
    void Clear(std::size_t core);

private:
    struct Reservation {
        std::uint32_t address{};
        unsigned bytes{};
    };
    unsigned granule_;
    std::array<Reservation, 4> slots_{};
};

} // namespace RgdsArm11
