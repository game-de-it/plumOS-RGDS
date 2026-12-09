#!/bin/bash
set -euo pipefail

project=$(cd "$(dirname "$0")/../.." && pwd)
runtime=${1:?Pass the unpacked RGDS runtime}
libraries=$runtime/apps/portmaster/adapter/lib/aarch64
install -m755 "$project/rootfs/usr/lib/plumos-rgds/frontend/bin/plumos-audio-output" \
    "$runtime/bin/plumos-audio-output"
# pygame.mixer's bundled SDL_mixer links to these two system libraries.
for soname in libgthread-2.0.so.0 librt.so.1; do
    install -m644 "$libraries/$soname" "$runtime/apps/pyxel/lib/$soname"
done
