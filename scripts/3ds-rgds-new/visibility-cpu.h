#pragma once

#include <atomic>
#include <cstdint>
#include "core/memory.h"
#include "video_core/rgds_visibility.h"

namespace RgdsVisibility {

inline std::atomic<bool> translated_vram_code{};

// Non-PICA device helpers use a pointer whose bounds and use are unknown here.
inline u8* PhysicalPointerForObserver(Memory::MemorySystem& memory, PAddr address) {
    if (Recording() && address >= Memory::VRAM_PADDR && address < Memory::VRAM_PADDR_END) {
        Opaque(2);
    }
    return memory.GetPhysicalPointer(address);
}

} // namespace RgdsVisibility
