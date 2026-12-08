#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string_view>
#include <thread>

namespace RgdsVisibility {

constexpr std::uint32_t VramStart = 0x18000000;
constexpr std::uint32_t VramSize = 0x00600000;
constexpr std::uint64_t MaxRecords = 3000000;

enum class Kind : std::uint32_t {
    VBlank = 1, Read, MayWrite, Overwrite, Opaque, DrawBegin, DrawEnd, SegmentStart, Done,
    NoWriteDraw, Abort,
};

struct Record {
    Kind kind;
    std::uint32_t source;
    std::uint32_t address;
    std::uint32_t size;
    std::uint64_t data;
};

static_assert(sizeof(Record) == 24);

inline const char* arm_path = std::getenv("PLUMOS_RGDS_VIS_ARM");
inline const char* output_path = std::getenv("PLUMOS_RGDS_VIS_OUT");
inline const bool skip_no_effect = [] {
    const char* value = std::getenv("PLUMOS_RGDS_VIS_SKIP");
    return value && std::string_view(value) == "1";
}();
inline unsigned long long skipped_draws{};
inline unsigned long long stencil_shader_requests{};

// The pinned FramebufferConfig uses bits 0 through 12 of its raw cache key.
// Native NO_OP shaders carry a distinct key across cached and uncached runs.
inline constexpr std::uint32_t NativeColorNoOp = 1u << 13;
inline const bool simplify_native_color_noop = [] {
    const char* value = std::getenv("PLUMOS_RGDS_VIS_STENCIL");
    return value && std::string_view(value) == "1";
}();

namespace Detail {
inline std::atomic<bool> recording{};
inline std::mutex mutex;
inline std::FILE* file{};
inline std::array<char, 256 * 1024> buffer;
inline std::uint64_t next_draw{}, vblank{}, end_vblank{}, records{};
inline std::thread::id draw_thread;
inline std::uint64_t open_draw{};

inline void Finish(bool complete) {
    if (!file)
        return;
    const Record end{complete ? Kind::Done : Kind::Abort, 0, 0, 0, records};
    const bool written = std::fwrite(&end, sizeof(end), 1, file) == 1;
    const bool closed = std::fclose(file) == 0;
    file = nullptr;
    recording.store(false, std::memory_order_release);
    std::fprintf(stderr, "RGDS VIS %s %llu\n", complete && written && closed ? "DONE" : "ABORT",
                 static_cast<unsigned long long>(records));
}

inline void Append(Record event) {
    if (!file)
        return;
    if (records >= MaxRecords || std::fwrite(&event, sizeof(event), 1, file) != 1) {
        Finish(false);
        return;
    }
    ++records;
}
} // namespace Detail

inline bool Recording() {
    return Detail::recording.load(std::memory_order_acquire);
}

inline bool InDraw() {
    if (!Recording())
        return false;
    std::scoped_lock lock{Detail::mutex};
    return Detail::open_draw && Detail::draw_thread == std::this_thread::get_id();
}

inline bool TouchesVram(std::uint32_t address, std::uint64_t size) {
    return size && address < VramStart + VramSize &&
           (address >= VramStart || size > VramStart - address);
}

inline void Access(Kind kind, std::uint32_t address, std::uint64_t size, std::uint32_t source) {
    if (!Recording() || !TouchesVram(address, size))
        return;

    const std::uint32_t start = address < VramStart ? VramStart : address;
    const std::uint64_t last = VramStart + VramSize - address;
    const std::uint32_t end = address + static_cast<std::uint32_t>(size < last ? size : last);
    std::scoped_lock lock{Detail::mutex};
    if (Detail::open_draw && Detail::draw_thread != std::this_thread::get_id()) {
        Detail::Append({Kind::Opaque, source, 0, 0, 0});
    }
    Detail::Append({kind, source, start, end - start, 0});
}

inline void Read(std::uint32_t address, std::uint64_t size, std::uint32_t source) {
    Access(Kind::Read, address, size, source);
}

inline void Write(std::uint32_t address, std::uint64_t size, std::uint32_t source) {
    Access(Kind::MayWrite, address, size, source);
}

inline void Overwrite(std::uint32_t address, std::uint64_t size, std::uint32_t source) {
    Access(Kind::Overwrite, address, size, source);
}

inline void Opaque(std::uint32_t source) {
    if (!Recording())
        return;
    std::scoped_lock lock{Detail::mutex};
    Detail::Append({Kind::Opaque, source, 0, 0, 0});
}

class Draw {
public:
    Draw() {
        if (!Recording())
            return;
        std::scoped_lock lock{Detail::mutex};
        if (Detail::open_draw) {
            Detail::Append({Kind::Opaque, 14, 0, 0, 0});
            return;
        }
        ordinal = ++Detail::next_draw;
        Detail::open_draw = ordinal;
        Detail::draw_thread = std::this_thread::get_id();
        Detail::Append({Kind::DrawBegin, 0, 0, 0, ordinal});
    }

    ~Draw() {
        if (!ordinal)
            return;
        std::scoped_lock lock{Detail::mutex};
        Detail::Append({Kind::DrawEnd, 0, 0, 0, ordinal});
        Detail::open_draw = 0;
    }

    Draw(const Draw&) = delete;
    Draw& operator=(const Draw&) = delete;

private:
    std::uint64_t ordinal{};
};

inline bool NoWriteDraw(std::uint32_t reason) {
    if (skip_no_effect)
        ++skipped_draws;
    if (Recording()) {
        std::scoped_lock lock{Detail::mutex};
        Detail::Append({Kind::NoWriteDraw, reason, 0, 0,
                        skip_no_effect ? skipped_draws : 0});
    }
    return skip_no_effect;
}

inline void FrameBoundary() {
    if (!arm_path || !output_path)
        return;
    using namespace Detail;
    std::scoped_lock lock{mutex};
    ++vblank;
    if (file && vblank == end_vblank)
        Finish(open_draw == 0);
    if (!file) {
        std::FILE* arm = std::fopen(arm_path, "r");
        if (!arm)
            return;
        unsigned frames{};
        const bool requested = std::fscanf(arm, "%u", &frames) == 1 && frames && frames <= 600;
        std::fclose(arm);
        std::remove(arm_path);
        if (!requested)
            return;
        file = std::fopen(output_path, "wb");
        if (!file)
            return;
        std::setvbuf(file, buffer.data(), _IOFBF, buffer.size());
        constexpr std::array magic{'R', 'G', 'D', 'S', 'V', 'I', 'S', '1'};
        constexpr std::array bounds{VramStart, VramSize};
        records = 0;
        next_draw = 0;
        end_vblank = vblank + frames;
        if (std::fwrite(magic.data(), 1, magic.size(), file) != magic.size() ||
            std::fwrite(bounds.data(), sizeof(bounds[0]), bounds.size(), file) != bounds.size()) {
            Finish(false);
            return;
        }
        Append({Kind::SegmentStart, 0, 0, 0, vblank});
        recording.store(true, std::memory_order_release);
    }
    Append({Kind::VBlank, 0, 0, 0, vblank});
}

} // namespace RgdsVisibility
