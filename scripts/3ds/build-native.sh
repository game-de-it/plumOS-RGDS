#!/bin/bash
set -euo pipefail
scripts=$(cd "$(dirname "$0")" && pwd)
source "$scripts/bookworm-compat.sh"

if [ "${1:-}" != --libraries ]; then
    python3 "$scripts/patch-native.py" /out/source
fi
build=/out/build-native
cmake -S /out/source -B "$build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_FLAGS_RELEASE="-O3 -DNDEBUG -mcpu=cortex-a55" \
    -DCMAKE_CXX_FLAGS_RELEASE="-O3 -DNDEBUG -mcpu=cortex-a55 -fno-semantic-interposition" \
    -DENABLE_LIBRETRO=OFF -DENABLE_QT=OFF -DENABLE_QT_TRANSLATION=OFF \
    -DENABLE_SDL2=ON -DUSE_SYSTEM_SDL2=ON \
    -DENABLE_VULKAN=ON -DENABLE_OPENGL=OFF -DENABLE_SOFTWARE_RENDERER=OFF \
    -DENABLE_WEB_SERVICE=OFF -DENABLE_SCRIPTING=OFF -DENABLE_GDBSTUB=OFF \
    -DENABLE_OPENAL=OFF -DENABLE_ROOM=OFF -DENABLE_ROOM_STANDALONE=OFF \
    -DENABLE_CUBEB=OFF -DENABLE_LIBUSB=OFF -DENABLE_FFMPEG=OFF \
    -DENABLE_BUILTIN_KEYBLOB=OFF -DENABLE_TESTS=OFF -DENABLE_LTO=OFF \
    -DCITRA_WARNINGS_AS_ERRORS=OFF \
    -DUSE_SYSTEM_BOOST=ON -DUSE_SYSTEM_OPENSSL=ON -DUSE_SYSTEM_CRYPTOPP=ON \
    -DUSE_SYSTEM_FAAD=ON -DUSE_SYSTEM_XXHASH=ON -DUSE_SYSTEM_ZSTD=OFF \
    -DUSE_SYSTEM_SPIRV_TOOLS=ON -DUSE_SYSTEM_GLSLANG=ON
if [ "${1:-}" = --libraries ]; then
    cmake --build "$build" --target citra_core video_core audio_core input_common --parallel "${JOBS:-5}" -- -k 0
    exit
fi
cmake --build "$build" --target azahar-rgds --parallel "${JOBS:-5}" -- -k 0
install -Dm755 "$build/bin/Release/azahar-rgds" /bundle/azahar-rgds
strip --strip-unneeded /bundle/azahar-rgds
