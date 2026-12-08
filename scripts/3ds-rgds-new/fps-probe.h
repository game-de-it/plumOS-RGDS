#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string_view>

namespace RgdsFpsProbe {

enum class Mode { Off, Baseline, Lcd5, Submit5, Raster5, Raster0, Raster30 };

inline const char* mode_name = std::getenv("PLUMOS_RGDS_FPS_PROBE_MODE");
inline const char* arm_path = std::getenv("PLUMOS_RGDS_FPS_PROBE_ARM");
inline const Mode mode = [] {
    const std::string_view value = mode_name ? std::string_view{mode_name} : std::string_view{};
    if (value == "baseline") return Mode::Baseline;
    if (value == "lcd5") return Mode::Lcd5;
    if (value == "submit5") return Mode::Submit5;
    if (value == "raster5") return Mode::Raster5;
    if (value == "raster0") return Mode::Raster0;
    if (value == "raster30") return Mode::Raster30;
    return Mode::Off;
}();

struct Counters {
    unsigned long long host_present{}, host_held{};
    unsigned long long raster_requested{}, raster_skipped{};
    unsigned long long submit_requested{}, submit_skipped{};
    unsigned long long allowed_guest_epochs{};
};

inline Counters counters;
inline bool active{};
inline bool guest_gate_open{true};
inline unsigned long long first_epoch{}, last_display_slot{};

inline unsigned long long MonotonicUs() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<unsigned long long>(now.tv_sec) * 1000000 + now.tv_nsec / 1000;
}

inline bool Enabled() {
    return active;
}

inline bool DropRaster() {
    return active && (mode == Mode::Raster5 || mode == Mode::Raster0 || mode == Mode::Raster30) &&
           !guest_gate_open;
}

inline bool DropSubmit() {
    return active && mode == Mode::Submit5 && !guest_gate_open;
}

inline bool CapPresentation() {
    return active && mode != Mode::Baseline && mode != Mode::Raster30;
}

inline bool PresentAtFive() {
    // Wall time controls the physical display. The independent guest gate is
    // anchored to the emulated VBlank, so slowing the game cannot bias its ratio.
    const auto slot = MonotonicUs() / 200000;
    if (slot == last_display_slot)
        return false;
    last_display_slot = slot;
    return true;
}

inline void BeginGuestVBlank(unsigned long long vblank) {
    if (!active) {
        if (mode == Mode::Off || !arm_path)
            return;
        std::FILE* arm = std::fopen(arm_path, "r");
        if (!arm)
            return;
        std::fclose(arm);
        std::remove(arm_path);
        active = true;
        first_epoch = vblank;
        std::fprintf(stderr, "RGDS PROBE START %s %llu %llu\n", mode_name, vblank, MonotonicUs());
    }

    switch (mode) {
    case Mode::Raster0:
        guest_gate_open = false;
        break;
    case Mode::Raster30:
        // Diagnostic only. Skipped draws may produce data read later by the guest.
        // Alternate raster work without changing guest VBlank or host presentation.
        guest_gate_open = (vblank - first_epoch) % 2 == 0;
        break;
    case Mode::Submit5:
    case Mode::Raster5:
        guest_gate_open = (vblank - first_epoch) % 12 == 0;
        break;
    default:
        guest_gate_open = true;
        break;
    }
    counters.allowed_guest_epochs += guest_gate_open;
}

inline void CompleteGuestVBlank(unsigned long long vblank) {
    if (!active || vblank % 15 != 0)
        return;
    std::fprintf(stderr, "RGDS PROBE SAMPLE %llu %llu %llu %llu %llu %llu %llu %llu %llu\n",
                 vblank, MonotonicUs(), counters.host_present, counters.host_held,
                 counters.raster_requested, counters.raster_skipped, counters.submit_requested,
                 counters.submit_skipped, counters.allowed_guest_epochs);
}

} // namespace RgdsFpsProbe
