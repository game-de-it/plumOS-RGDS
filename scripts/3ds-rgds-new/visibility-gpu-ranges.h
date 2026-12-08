#pragma once

#include <cstdint>
#include <limits>

#include "video_core/rgds_visibility.h"

namespace RgdsVisibility::GpuMemory {

inline constexpr std::uint32_t Color = 3;
inline constexpr std::uint32_t Depth = 4;
inline constexpr std::uint32_t Texture = 5;
inline constexpr std::uint32_t Vertex = 6;
inline constexpr std::uint32_t Lcd = 7;
inline constexpr std::uint32_t CpuVisibility = 20;
inline constexpr std::uint32_t CpuInvalidate = 21;
inline constexpr std::uint32_t CacheReset = 22;

inline constexpr std::uint64_t VramStart = 0x18000000;
inline constexpr std::uint64_t VramEnd = 0x18600000;
inline constexpr std::uint64_t AddressEnd = std::uint64_t{1} << 32;

inline bool Valid(std::uint32_t address, std::uint64_t size) {
    return size <= AddressEnd - address;
}

inline void ReadSpan(std::uint32_t address, std::uint64_t size, std::uint32_t source) {
    if (!Recording() || size == 0)
        return;
    if (!Valid(address, size)) {
        Opaque(source);
        return;
    }
    Read(address, size, source);
}

inline void MayWriteSpan(std::uint32_t address, std::uint64_t size, std::uint32_t source) {
    if (!Recording() || size == 0)
        return;
    if (!Valid(address, size)) {
        Opaque(source);
        return;
    }
    if (InDraw() && (source == Color || source == Depth) &&
        (address < VramStart || address + size > VramEnd)) {
        // The dependency analysis only knows about VRAM. An actual
        // framebuffer write elsewhere cannot be proven invisible by it.
        Opaque(source);
    }
    Write(address, size, source);
}

} // namespace RgdsVisibility::GpuMemory
