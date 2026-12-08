#!/bin/bash
# Boost 1.74 on Bookworm leaves required declarations out of these headers.
ensure_boost_include() {
    local header=/usr/include/boost/$1
    local include="#include <$2>"
    local timestamp
    if ! grep -qF "$include" "$header"; then
        # Keep incremental builds valid when the same container patch is reapplied.
        timestamp=$(mktemp)
        touch -r "$header" "$timestamp"
        sed -i "1i $include" "$header"
        touch -r "$timestamp" "$header"
        rm -f "$timestamp"
    fi
}
for header in list.hpp set.hpp unordered_collections_load_imp.hpp; do
    ensure_boost_include "serialization/$header" boost/serialization/library_version_type.hpp
done
ensure_boost_include serialization/optional.hpp boost/serialization/version.hpp
ensure_boost_include icl/right_open_interval.hpp boost/concept_check.hpp
ensure_boost_include asio/awaitable.hpp utility

# Boost 1.74 predates BOOST_ARCH_WORD_BITS. Use the ARM64 compiler define so
# Azahar enters its Dynarmic and shader JIT paths on the RGDS.
arch=/out/source/src/common/arch.h
if ! grep -qF '#if defined(__aarch64__)' "$arch"; then
    cat >> "$arch" <<'ARCH'

#if defined(__aarch64__)
#undef CITRA_ARCH_arm64
#define CITRA_ARCH_arm64 1
#endif
ARCH
fi

# Bookworm's AArch64 GCC provides IEEE half precision as __fp16 in C++.
pica_types=/out/source/src/video_core/pica_types.h
if grep -qF 'std::bit_cast<_Float16>' "$pica_types"; then
    sed -i 's/std::bit_cast<_Float16>/std::bit_cast<__fp16>/' "$pica_types"
fi

# Boost 1.74's static and small vectors do not model C++20 contiguous_range.
video=/out/source/src/video_core
if grep -qF 'cube_surface, upload_copies);' "$video/rasterizer_cache/rasterizer_cache.h"; then
    sed -i 's/cube_surface, upload_copies);/cube_surface, std::span{upload_copies.data(), upload_copies.size()});/' \
        "$video/rasterizer_cache/rasterizer_cache.h"
fi
if grep -qF '"main", interface_ids);' "$video/shader/generator/spv_fs_shader_gen.cpp"; then
    sed -i 's/"main", interface_ids);/"main", std::span{interface_ids.data(), interface_ids.size()});/' \
        "$video/shader/generator/spv_fs_shader_gen.cpp"
fi
if grep -qF 'MakeInitBarriers(aspect, raw_images, barriers);' "$video/renderer_vulkan/vk_texture_runtime.cpp"; then
    sed -i 's/MakeInitBarriers(aspect, raw_images, barriers);/MakeInitBarriers(aspect, std::span{raw_images.data(), raw_images.size()}, barriers);/' \
        "$video/renderer_vulkan/vk_texture_runtime.cpp"
fi

if ! grep -qF 'Boost::regex' /out/source/src/citra_libretro/CMakeLists.txt; then
    sed -i 's/COMPONENTS container locale serialization iostreams REQUIRED/COMPONENTS container locale serialization iostreams regex REQUIRED/' \
        /out/source/CMakeLists.txt
    cat >> /out/source/src/citra_libretro/CMakeLists.txt <<'CMAKE'

target_link_libraries(citra_libretro PRIVATE Boost::regex)
target_link_options(citra_libretro PRIVATE -Wl,--no-undefined)
CMAKE
fi
