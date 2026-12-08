#pragma once

#include <charconv>
#include <cstdlib>
#include <string_view>

namespace RgdsArm11LegacyBudget {

inline unsigned Cycles() {
    static const unsigned cycles = [] {
        const char* environment = std::getenv("PLUMOS_RGDS_ARM11_NEW_PACKET_CYCLES");
        if (!environment) return 0u;
        const std::string_view value{environment};
        const char* end = value.data() + value.size();
        unsigned count{};
        const auto result = std::from_chars(value.data(), end, count);
        return result.ec == std::errc{} && result.ptr == end && count <= 256 ? count : 0u;
    }();
    return cycles;
}

inline bool Linked() {
    static const bool enabled = [] {
        const char* environment = std::getenv("PLUMOS_RGDS_ARM11_NEW_PACKET_LINKED");
        return Cycles() && environment && std::string_view{environment} == "1";
    }();
    return enabled;
}

} // namespace RgdsArm11LegacyBudget
