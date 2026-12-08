#pragma once

#include <algorithm>

#include <dynarmic/backend/arm64/rgds_legacy_budget_config.h>
#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/optimization_flags.h>
#include "core/core_timing.h"

namespace RgdsArm11LegacyBudget {

inline void Configure(Dynarmic::A32::UserConfig& config) {
    if (!Cycles() || Linked()) return;
    // The baseline packet mode keeps its dispatcher between blocks. The linked
    // mode instead emits a direct-edge check in the A32 backend.
    config.optimizations &= ~(Dynarmic::OptimizationFlag::BlockLinking |
                              Dynarmic::OptimizationFlag::ReturnStackBuffer);
}

struct Window {
    const Core::Timing::Timer* timer{};
    u64 start{};
    u64 budget{};
};

inline thread_local Window active;

class Scope {
public:
    explicit Scope(const Window& window) : saved(active) { active = window; }
    ~Scope() { active = saved; }

    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    const Window saved;
};

inline u64 GuestTicksRemaining(const Core::Timing::Timer& timer) {
    return static_cast<u64>(std::max<s64>(0, timer.GetDowncount()));
}

inline u64 TicksRemaining(const Core::Timing::Timer& timer) {
    const auto whole_slice = GuestTicksRemaining(timer);
    if (active.timer != &timer) return whole_slice;
    const u64 now = timer.GetTicks();
    if (now < active.start || now - active.start >= active.budget) return 0;
    return std::min(whole_slice, active.budget - (now - active.start));
}

struct PacketResult {
    Dynarmic::HaltReason halt{};
    u64 elapsed{};
    u64 budget{};
};

inline PacketResult Run(Dynarmic::A32::Jit& legacy, Core::Timing::Timer& timer, u64 quota) {
    const auto budget = std::min({quota, static_cast<u64>(Cycles()), TicksRemaining(timer)});
    if (!budget) return {};
    const auto start = timer.GetTicks();
    const Scope scope{{&timer, start, budget}};

    // A block already underway can run past a quota. Dynarmic accounts all of
    // its ticks through the unchanged callback and reports its actual halt.
    const auto halt = legacy.Run();
    const auto end = timer.GetTicks();
    return {halt, end >= start ? end - start : 0, budget};
}

} // namespace RgdsArm11LegacyBudget
