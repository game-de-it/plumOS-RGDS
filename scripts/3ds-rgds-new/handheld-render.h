#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "video_core/pica/regs_internal.h"

namespace RgdsHandheldRender {

inline const bool reuse_fragment_config = [] {
    const char* value = std::getenv("PLUMOS_RGDS_HANDHELD_FRAGMENT_CACHE");
    return value && std::string_view(value) == "1";
}();

inline unsigned long long fragment_requests{};
inline unsigned long long fragment_hits{};

struct FragmentOptions {
    std::uint32_t user_config;
    bool omit_fragment_depth;
    bool hardware_scissor;
    bool fast_paths;

    bool operator==(const FragmentOptions&) const = default;
};

class FragmentRequest {
public:
    FragmentRequest(const Pica::RegsInternal& regs, FragmentOptions options_, std::uint64_t hash_,
                    bool stencil_variant_)
        : options{options_}, hash{hash_}, stencil_variant{stencil_variant_} {
        std::memcpy(words.data(), regs.reg_array.data() + FirstWord, sizeof(words));
    }

    bool Matches(const Pica::RegsInternal& regs, FragmentOptions requested_options) const {
        return options == requested_options &&
               std::memcmp(words.data(), regs.reg_array.data() + FirstWord, sizeof(words)) == 0;
    }

    std::uint64_t Hash() const { return hash; }
    bool IsStencilVariant() const { return stencil_variant; }

private:
    // FSConfig reads rasterizer, texturing, framebuffer and lighting state.
    // Include all four contiguous register blocks so an unrelated change can
    // cause a cache miss, while a shader-relevant change cannot cause a hit.
    static constexpr std::size_t FirstWord = PICA_REG_INDEX(rasterizer);
    static constexpr std::size_t EndWord = PICA_REG_INDEX(pipeline);
    static_assert(FirstWord < PICA_REG_INDEX(texturing) &&
                  PICA_REG_INDEX(texturing) < PICA_REG_INDEX(framebuffer) &&
                  PICA_REG_INDEX(framebuffer) < PICA_REG_INDEX(lighting) &&
                  PICA_REG_INDEX(lighting) < EndWord && EndWord <= Pica::RegsInternal::NUM_REGS);

    FragmentOptions options;
    std::uint64_t hash;
    bool stencil_variant;
    std::array<std::uint32_t, EndWord - FirstWord> words;
};

} // namespace RgdsHandheldRender
