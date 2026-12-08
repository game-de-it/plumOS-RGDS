#pragma once

#include <cstdlib>
#include <string_view>

namespace RgdsMonoDisplay {

inline const bool enabled = [] {
    const char* value = std::getenv("PLUMOS_RGDS_MONO_DISPLAY");
    return !value || std::string_view{value} == "1";
}();

inline const bool trace = [] {
    const char* value = std::getenv("PLUMOS_RGDS_MONO_TRACE");
    return value && std::string_view{value} == "1";
}();

inline unsigned long long presented_left_eye{}, presented_right_eye{}, presented_bottom{};

} // namespace RgdsMonoDisplay
