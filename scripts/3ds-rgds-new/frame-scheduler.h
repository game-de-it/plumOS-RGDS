#pragma once

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <string_view>

namespace RgdsFrameScheduler {

inline bool Option(const char* name, bool fallback = false) {
    const char* value = std::getenv(name);
    return value ? std::string_view(value) == "1" : fallback;
}

inline const bool enabled = Option("PLUMOS_RGDS_NEW_RENDERER");
inline const bool reuse_render_area = enabled && Option("PLUMOS_RGDS_NEW_RENDER_AREA", true);
inline const bool paced_submission = enabled && Option("PLUMOS_RGDS_NEW_SUBMISSIONS", true);
inline const bool virtual_pacing = enabled && Option("PLUMOS_RGDS_NEW_VBLANK_PACING");

struct Counters {
    unsigned long long vblanks{}, upper_swaps{}, lower_swaps{}, draws{};
    unsigned long long opened_passes{}, retained_passes{}, submitted_batches{};
};

inline Counters counters;

inline unsigned long long MonotonicUs() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<unsigned long long>(now.tv_sec) * 1000000 + now.tv_nsec / 1000;
}

inline void CompleteGuestVBlank() {
    if (++counters.vblanks % 15 != 0 || !enabled)
        return;

    // Guest draws retain their side effects, even on VBlanks kept off the LCDs.
    std::fprintf(stderr, "RGDS NEW FRAME %llu %llu %llu %llu %llu 0\n", MonotonicUs(),
                 counters.vblanks, counters.upper_swaps, counters.lower_swaps, counters.draws);
    std::fprintf(stderr, "RGDS NEW GPU %llu %llu %llu %llu\n", counters.vblanks,
                 counters.opened_passes, counters.retained_passes, counters.submitted_batches);
}

class SubmissionBudget {
public:
    using Clock = std::chrono::steady_clock;

    void RecordDraw() {
        if (draws++ == 0)
            started = Clock::now();
    }

    bool ShouldDispatch() const {
        // Keep work in a single batch across short passes, but give the GPU work
        // while the guest continues producing commands on a longer sequence.
        return draws >= 96 || (draws >= 32 && Clock::now() - started >= std::chrono::milliseconds(3));
    }

    void Submitted() { draws = 0; }

private:
    unsigned draws{};
    Clock::time_point started{};
};
} // namespace RgdsFrameScheduler
