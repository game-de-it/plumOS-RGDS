// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string_view>

namespace RgdsProducer {

inline const bool enabled = [] {
    const auto* value = std::getenv("PLUMOS_RGDS_PRODUCER_LISTS");
    return value && std::string_view(value) == "1";
}();

inline const bool thread_enabled = enabled || [] {
    const auto* path = std::getenv("PLUMOS_RGDS_PRODUCER_THREADS");
    return path && *path;
}();

inline std::FILE* ThreadStream() {
    static auto* const stream = []() -> std::FILE* {
        const auto* path = std::getenv("PLUMOS_RGDS_PRODUCER_THREADS");
        return path && *path ? std::fopen(path, "w") : stderr;
    }();
    return stream;
}

inline std::uint64_t NowNs() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<std::uint64_t>(now.tv_sec) * 1'000'000'000 + now.tv_nsec;
}

struct Submission {
    std::uint64_t id{};
    std::uint32_t tid{};
    std::uint32_t pc{};
};

inline thread_local Submission submission;
inline thread_local std::uint64_t next_id;
inline thread_local std::uint32_t active_tid;
inline thread_local std::uint32_t active_core = UINT32_MAX;

inline void Thread(std::uint32_t tid, std::uint32_t core) {
    if (thread_enabled && (tid != active_tid || core != active_core)) {
        active_tid = tid;
        active_core = core;
        if (auto* stream = ThreadStream()) {
            std::fprintf(stream, "RGDS PRODUCER THREAD %" PRIu64 " %" PRIu32 " %" PRIu32 "\n",
                         NowNs(), tid, core);
        }
    }
}

class SubmitScope {
public:
    explicit SubmitScope(std::uint32_t pc) {
        if (enabled) {
            previous = submission;
            submission = {++next_id, active_tid, pc};
        }
    }

    ~SubmitScope() {
        if (enabled) {
            submission = previous;
        }
    }

    SubmitScope(const SubmitScope&) = delete;
    SubmitScope& operator=(const SubmitScope&) = delete;

private:
    Submission previous{};
};

inline void List(const char* source, std::uint32_t physical, const void* host, std::uint32_t size) {
    if (!enabled || !host || !size) {
        return;
    }
    std::fprintf(stderr, "RGDS PRODUCER LIST %" PRIu64 " %" PRIu64 " %s %08" PRIx32
                         " %" PRIxPTR " %" PRIu32 " %" PRIu32 " %08" PRIx32 "\n",
                 NowNs(), submission.id, source, physical, reinterpret_cast<std::uintptr_t>(host),
                 size, submission.tid, submission.pc);
}

} // namespace RgdsProducer
