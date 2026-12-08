#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <time.h>
#include <unistd.h>

namespace RgdsProducerWrites {

enum Kind : std::uint32_t {
    Read = 1,
    Write,
    ExclusiveRead,
    ExclusiveWrite,
    Svc,
    Opaque,
    Frame,
    Begin,
    End,
};

struct Record {
    std::uint64_t ns;
    std::uint64_t descriptor;
    std::uint64_t host;
    std::uint32_t virtual_address;
    std::uint32_t physical;
    std::uint32_t guest_tid;
    std::uint32_t type_size;
};
static_assert(sizeof(Record) == 40);

inline const char* Path() {
    static const auto* path = std::getenv("PLUMOS_RGDS_PRODUCER_WRITES");
    return path && *path ? path : nullptr;
}

inline bool CaptureReads() {
    static const char* value = std::getenv("PLUMOS_RGDS_PRODUCER_WRITES_READS");
    return value && value[0] == '1' && value[1] == '\0';
}

inline std::uint32_t Option(const char* name, std::uint32_t fallback, std::uint32_t maximum) {
    const char* input = std::getenv(name);
    if (input && *input >= '1' && *input <= '9') {
        char* end{};
        const auto number = std::strtoul(input, &end, 10);
        if (!*end && number <= maximum) {
            return number;
        }
    }
    return fallback;
}

// ARM execution and emulated VBlank run on the same emulation thread. Other
// threads never tag accesses as guest JIT traffic or write the capture stream.
struct Trace {
    FILE* file{};
    std::array<char, 256 * 1024> buffer;
    std::uint32_t count{};
    std::uint32_t frames{};
    std::uint32_t tid{};
    const std::uint64_t* active_block{};
};
inline thread_local Trace trace;

inline std::uint64_t Timestamp() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<std::uint64_t>(now.tv_sec) * 1000000000 + now.tv_nsec;
}

inline bool Append(Kind kind, std::uint32_t size, std::uint64_t descriptor = 0,
                   const void* host = nullptr, std::uint32_t vaddr = 0,
                   std::uint32_t physical = 0) {
    const Record record{Timestamp(), descriptor, reinterpret_cast<std::uintptr_t>(host), vaddr,
                        physical, trace.tid, (static_cast<std::uint32_t>(kind) << 24) | size};
    return std::fwrite(&record, sizeof(record), 1, trace.file) == 1;
}

inline void Finish(const char* reason, std::uint32_t status) {
    const bool end_written = Append(End, status);
    const bool closed = std::fclose(trace.file) == 0;
    trace.file = nullptr;
    std::fprintf(stderr, "RGDS PRODUCER WRITES END %s count=%u frames=%u ns=%llu io_ok=%u\n",
                 reason, trace.count, trace.frames,
                 static_cast<unsigned long long>(Timestamp()),
                 static_cast<unsigned>(end_written && closed));
    std::fflush(stderr);
}

inline void FrameBoundary() {
    if (!Path()) {
        return;
    }
    static const std::string arm = std::string{Path()} + ".arm";
    static const auto max_frames = Option("PLUMOS_RGDS_PRODUCER_WRITES_FRAMES", 12, 120);
    if (trace.file) {
        ++trace.frames;
        if (!Append(Frame, trace.frames)) {
            Finish("io", 2);
        } else if (trace.frames >= max_frames) {
            Finish("frames", 0);
        }
        return;
    }
    if (unlink(arm.c_str()) != 0) {
        return;
    }
    trace.file = std::fopen(Path(), "wb");
    if (!trace.file) {
        std::perror("RGDS PRODUCER WRITES fopen");
        return;
    }
    setvbuf(trace.file, trace.buffer.data(), _IOFBF, trace.buffer.size());
    trace.frames = 0;
    trace.count = 0;
    if (!Append(Begin, CaptureReads() ? 1 : 0)) {
        Finish("io", 2);
        return;
    }
    std::fprintf(stderr, "RGDS PRODUCER WRITES BEGIN ns=%llu frames=%u reads=%u\n",
                 static_cast<unsigned long long>(Timestamp()), max_frames,
                 static_cast<unsigned>(CaptureReads()));
    std::fflush(stderr);
}

// The current block pointer is owned by that core's Dynarmic callbacks.
// Only memory callbacks activate this scope. SVC and other host-managed work
// do not inherit a previous guest store's attribution.
class AccessScope {
public:
    explicit AccessScope(const std::uint64_t& block) : active{trace.file != nullptr} {
        if (active) {
            trace.active_block = &block;
        }
    }
    ~AccessScope() {
        if (active) {
            trace.active_block = nullptr;
        }
    }
    AccessScope(const AccessScope&) = delete;
    AccessScope& operator=(const AccessScope&) = delete;

private:
    const bool active;
};

inline bool Observe(Kind kind) {
    return trace.file && trace.active_block &&
           ((kind != Read && kind != ExclusiveRead) || CaptureReads());
}

inline void Log(Kind kind, std::uint32_t bytes, std::uint64_t descriptor, const void* host = nullptr,
                std::uint32_t vaddr = 0, std::uint32_t physical = 0) {
    if (!trace.file) {
        return;
    }
    static const auto limit = Option("PLUMOS_RGDS_PRODUCER_WRITES_LIMIT", 1000000, 4000000);
    ++trace.count;
    if (!Append(kind, bytes, descriptor, host, vaddr, physical)) {
        Finish("io", 2);
    } else if (trace.count >= limit) {
        Finish("limit", 1);
    }
}

inline void Access(Kind kind, std::uint32_t width, const void* host, std::uint32_t vaddr,
                   std::uint32_t physical) {
    if (Observe(kind)) {
        Log(kind, width, *trace.active_block, host, vaddr, physical);
    }
}

} // namespace RgdsProducerWrites
