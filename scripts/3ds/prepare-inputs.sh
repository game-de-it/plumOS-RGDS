#!/bin/bash
set -euo pipefail
project=$1
retroarch=$2
work=$project/output/rgds-3ds
target=$project/output/inputs/azahar
revision=b354888d38e94d3d0df487ffa8be5759b1741ff4
native_key=$(
    cd "$project/scripts/3ds"
    shasum -a 256 Dockerfile bookworm-compat.sh build-native.sh patch-native.py \
        native-fragment.patch native-tev.patch native-lighting.patch native-tev-stage.patch \
        native-tev-rounding.patch native-tev-combiner.patch native-tev-range.patch native-tev-precision.patch \
        native-main.cpp direct-display.inc fps-overlay.inc rgds-controls.h build-kms.sh dual-kms.c |
        shasum -a 256 | cut -d ' ' -f 1
)
retroarch_key=$(cat "$project/scripts/3ds/build-retroarch.sh" "$project/scripts/retroarch/patch-rg-menu.py" \
    "$project/scripts/retroarch/apply-scaling-patches.sh" \
    "$project/scripts/retroarch/"{drm-blit,drm-fractional,gles-fractional}.patch |
    shasum -a 256 | cut -d ' ' -f 1)
mkdir -p "$work" "$target"
if [ -s "$target/azahar_libretro.so" ] && [ -s "$target/LICENSE" ] &&
   [ -x "$target/retroarch-vulkan-3ds" ] && [ -x "$target/retroarch-vulkan" ] &&
   grep -Fxq "$retroarch_key" "$target/RETROARCH_SOURCE" 2>/dev/null &&
   [ -s "$target/lib/libplumos-rgds-3ds-kms.so" ] &&
   grep -Fxq "$revision" "$target/SOURCE" 2>/dev/null && [ -x "$target/azahar-rgds" ] &&
   grep -Fxq "$native_key" "$target/NATIVE_SOURCE" 2>/dev/null; then
    exit 0
fi
if [ ! -d "$work/source/.git" ]; then
    git clone --depth 1 --branch 2127.1 https://github.com/azahar-emu/azahar.git "$work/source"
fi
test "$(git -C "$work/source" rev-parse HEAD)" = "$revision"
git -C "$work/source" submodule update --init --recursive --depth 1 --jobs 8

docker build --platform linux/arm64 -f "$project/scripts/3ds/Dockerfile" \
    -t plumos-rgds-azahar:bookworm "$project/scripts/3ds"
docker run --rm --network none --platform linux/arm64 \
    -e PLUMOS_AZAHAR_REVISION="$revision" \
    -e RGDS_RETROARCH_MENU_PATCH=/retroarch-patches/patch-rg-menu.py -e PLUMOS_RETROARCH_SOURCE="$retroarch_key" \
    -v "$work:/out" -v "$target:/bundle" -v "$project/scripts/3ds:/scripts:ro" \
    -v "$project/scripts/retroarch:/retroarch-patches:ro" \
    -v "$retroarch:/retroarch-source:ro" \
    plumos-rgds-azahar:bookworm bash -euc '
        if [ ! -s /bundle/azahar_libretro.so ] || [ ! -s /bundle/LICENSE ] ||
           [ ! -s /bundle/lib/libplumos-rgds-3ds-kms.so ] ||
           ! grep -qx "$PLUMOS_AZAHAR_REVISION" /bundle/SOURCE 2>/dev/null; then
            bash /scripts/build-core.sh
            bash /scripts/bundle-core.sh /bundle
        else
            bash /scripts/build-kms.sh /bundle
        fi
        if [ ! -x /bundle/retroarch-vulkan-3ds ] || [ ! -x /bundle/retroarch-vulkan ] ||
           ! grep -Fxq "$PLUMOS_RETROARCH_SOURCE" /bundle/RETROARCH_SOURCE 2>/dev/null; then
            bash /scripts/build-retroarch.sh /retroarch-source /bundle/retroarch-vulkan-3ds
            bash /scripts/build-retroarch.sh /retroarch-source /bundle/retroarch-vulkan vulkan
            printf "%s\n" "$PLUMOS_RETROARCH_SOURCE" >/bundle/RETROARCH_SOURCE
        fi
        bash /scripts/build-native.sh
    '
native_stamp=$(mktemp "$target/.NATIVE_SOURCE.XXXXXX")
printf '%s\n' "$native_key" >"$native_stamp"
mv -f "$native_stamp" "$target/NATIVE_SOURCE"
