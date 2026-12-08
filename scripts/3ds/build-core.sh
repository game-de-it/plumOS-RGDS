#!/bin/bash
set -euo pipefail
build=/out/build
source "$(dirname "$0")/bookworm-compat.sh"
cmake -S /out/source -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG -mcpu=cortex-a55" \
    -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG -mcpu=cortex-a55" \
    -DENABLE_LIBRETRO=ON -DENABLE_VULKAN=ON -DENABLE_OPENGL=OFF \
    -DENABLE_BUILTIN_KEYBLOB=OFF -DENABLE_TESTS=OFF -DENABLE_LTO=OFF \
    -DCITRA_WARNINGS_AS_ERRORS=OFF \
    -DUSE_SYSTEM_BOOST=ON -DUSE_SYSTEM_OPENSSL=ON -DUSE_SYSTEM_CRYPTOPP=ON \
    -DUSE_SYSTEM_FAAD=ON -DUSE_SYSTEM_XXHASH=ON -DUSE_SYSTEM_ZSTD=OFF \
    -DUSE_SYSTEM_SPIRV_TOOLS=ON -DUSE_SYSTEM_GLSLANG=ON "$@"
cmake --build "$build" --target citra_libretro --parallel "${JOBS:-3}" -- -k 0
