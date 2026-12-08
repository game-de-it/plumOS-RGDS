// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>

#include "core/rgds_producer_writes.h"

namespace RgdsPrepPica {

// The existing producer file reserves the top eight bits of type_size for the kind.
inline constexpr auto VertexInput = static_cast<RgdsProducerWrites::Kind>(10);
inline constexpr auto IndexInput = static_cast<RgdsProducerWrites::Kind>(11);
inline constexpr auto DrawState = static_cast<RgdsProducerWrites::Kind>(12);

inline const bool enabled = [] {
    const char* value = std::getenv("PLUMOS_RGDS_PREP_INPUTS");
    return value && value[0] == '1' && value[1] == '\0';
}();

inline bool Recording() {
    return enabled && RgdsProducerWrites::trace.file;
}

inline void Range(RgdsProducerWrites::Kind kind, std::uint32_t physical, const void* host,
                  std::uint64_t bytes) {
    if (!host || bytes > (std::uint64_t{1} << 32) - physical) {
        return;
    }
    const auto* source = static_cast<const std::uint8_t*>(host);
    while (bytes && RgdsProducerWrites::trace.file) {
        const auto size = static_cast<std::uint32_t>(std::min<std::uint64_t>(bytes, 0xffffff));
        RgdsProducerWrites::Log(kind, size, 0, source, 0, physical);
        bytes -= size;
        if (bytes) {
            source += size;
            physical += size;
        }
    }
}

} // namespace RgdsPrepPica
