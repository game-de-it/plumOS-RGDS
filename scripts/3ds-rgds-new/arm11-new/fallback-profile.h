#pragma once

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

#if __has_include("video_core/rgds_fps_probe.h")
#include "video_core/rgds_fps_probe.h"
#endif

namespace RgdsArm11Harness {

// Keep the instruction at the hand-off separate from the amount of work
// performed after it. A dispatch can run thousands of subsequent instructions.
class FallbackProfile {
public:
    using Clock = std::chrono::steady_clock;
    enum class Path : unsigned { Step, Slice, Packet };

    bool Active() {
#if __has_include("video_core/rgds_fps_probe.h")
        static const bool enabled = [] {
            const char* value = std::getenv("PLUMOS_RGDS_ARM11_FALLBACK_PROFILE");
            return value && std::string_view{value} == "1";
        }();
        if (!enabled || !RgdsFpsProbe::Enabled() || reported_) return false;
        if (!start_) start_ = Clock::now();
        return true;
#else
        return false;
#endif
    }

    void Add(Path path, unsigned reason, bool thumb, std::optional<std::uint32_t> instruction,
             std::uint64_t ticks) {
        const auto group = (static_cast<std::uint64_t>(path) << 8) | reason;
        const auto key = (group << 34) | (std::uint64_t{instruction.has_value()} << 33) |
                         (std::uint64_t{thumb} << 32) | instruction.value_or(0);
        auto found = records_.find(key);
        if (found == records_.end()) {
            if (records_.size() == max_distinct) {
                ++dropped_.calls;
                dropped_.ticks += ticks;
                return;
            }
            found = records_.emplace(key, Count{}).first;
        }
        ++found->second.calls;
        found->second.ticks += ticks;
    }

    void Report(unsigned core, Clock::time_point now) {
        using namespace std::chrono;
        if (!start_ || now - *start_ < seconds{8} || reported_) return;
        reported_ = true;
        std::vector<std::pair<std::uint64_t, Count>> rows(records_.begin(), records_.end());
        std::ranges::sort(rows, {}, &std::pair<std::uint64_t, Count>::first);
        for (const auto& [key, count] : rows) {
            std::fprintf(stderr,
                         "RGDS ARM11 FALLBACK core=%u path=%u reason=%u isa=%u known=%u "
                         "word=%08x calls=%llu ticks=%llu\n",
                         core, unsigned(key >> 42), unsigned((key >> 34) & 255),
                         unsigned((key >> 32) & 1), unsigned((key >> 33) & 1),
                         static_cast<unsigned>(key & 0xffffffff),
                         static_cast<unsigned long long>(count.calls),
                         static_cast<unsigned long long>(count.ticks));
        }
        std::fprintf(stderr, "RGDS ARM11 FALLBACK_WINDOW core=%u elapsed_us=%lld entries=%zu "
                             "dropped_calls=%llu dropped_ticks=%llu\n",
                     core, static_cast<long long>(duration_cast<microseconds>(now - *start_).count()),
                     rows.size(), static_cast<unsigned long long>(dropped_.calls),
                     static_cast<unsigned long long>(dropped_.ticks));
    }

private:
    struct Count { std::uint64_t calls{}, ticks{}; };
    static constexpr std::size_t max_distinct = 4096;
    std::unordered_map<std::uint64_t, Count> records_;
    std::optional<Clock::time_point> start_;
    Count dropped_;
    bool reported_{};
};

} // namespace RgdsArm11Harness
