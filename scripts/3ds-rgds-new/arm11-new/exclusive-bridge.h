#pragma once

#include <cstdlib>
#include <string_view>

#include <dynarmic/interface/A32/a32.h>

#include "exclusive.h"

namespace RgdsArm11ExclusiveBridge {

enum class Effect { None, Load, Stored, Lost };

struct Outcome {
    RgdsArm11::StepResult result{RgdsArm11::StepResult::Unsupported};
    Effect effect{Effect::None};
};

using Allow = bool (*)(void*, std::uint32_t address, bool write);

inline bool Enabled() {
#if defined(__aarch64__)
    static const bool enabled = [] {
        const char* env = std::getenv("PLUMOS_RGDS_ARM11_NEW_EXCLUSIVE");
        return env && std::string_view{env} == "1";
    }();
    return enabled;
#else
    return false;
#endif
}

inline bool IsWord(std::uint32_t instruction) {
    const bool read = (instruction & 0x0ff00fff) == 0x01900f9f;
    const bool write = (instruction & 0x0ff00ff0) == 0x01800f90;
    const auto rn = (instruction >> 16) & 15;
    const auto rd = (instruction >> 12) & 15;
    const auto rt = instruction & 15;
    return (instruction >> 28) != 15 && rn != 15 && rd != 15 &&
           (read || (write && rt != 15 && rd != rn && rd != rt));
}

#if defined(__aarch64__)
struct SharedMonitor {
    Dynarmic::A32::Jit& legacy;
    void* context;
    Allow allow;
    Effect effect{};

    static bool Load(void* context, std::uint32_t address, unsigned bytes, std::uint64_t& value) {
        auto& self = *static_cast<SharedMonitor*>(context);
        if (bytes != 4 || !self.allow(self.context, address, false)) return false;
        std::uint32_t word{};
        if (!self.legacy.TryReadExclusiveWord(address, word)) return false;
        value = word;
        self.effect = Effect::Load;
        return true;
    }

    static RgdsArm11::StoreExclusive Store(void* context, std::uint32_t address,
                                          unsigned bytes, std::uint64_t value) {
        auto& self = *static_cast<SharedMonitor*>(context);
        if (bytes != 4 || !self.allow(self.context, address, true)) {
            return RgdsArm11::StoreExclusive::Fault;
        }
        bool stored{};
        if (!self.legacy.TryWriteExclusiveWord(address, static_cast<std::uint32_t>(value), stored)) {
            return RgdsArm11::StoreExclusive::Fault;
        }
        self.effect = stored ? Effect::Stored : Effect::Lost;
        return stored ? RgdsArm11::StoreExclusive::Stored : RgdsArm11::StoreExclusive::LostReservation;
    }
};
#endif

inline Outcome StepWord(RgdsArm11::State& state, Dynarmic::A32::Jit& legacy,
                        std::uint32_t instruction, void* context, Allow allow) {
#if defined(__aarch64__)
    if (!IsWord(instruction) || !allow) return {};
    SharedMonitor monitor{legacy, context, allow};
    const RgdsArm11::ExclusiveAccess access{&monitor, SharedMonitor::Load, SharedMonitor::Store};
    const auto result = RgdsArm11::StepExclusive(state, access, instruction);
    return {result, monitor.effect};
#else
    (void)state;
    (void)legacy;
    (void)instruction;
    (void)context;
    (void)allow;
    return {};
#endif
}

} // namespace RgdsArm11ExclusiveBridge
