#!/bin/bash
set -euo pipefail

destination=${1:?Pass the MAME 2010 input directory}
mkdir -p "$destination"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

fetch() {
    local name=$1 checksum=$2 url=$3
    if [ ! -s "$destination/$name" ]; then
        curl -fLsS --retry 2 "$url" -o "$work/$name"
        printf '%s  %s\n' "$checksum" "$work/$name" | shasum -a 256 -c
        mv "$work/$name" "$destination/$name"
    fi
    printf '%s  %s\n' "$checksum" "$destination/$name" | shasum -a 256 -c
}

fetch mame2010_libretro.so.zip 8f04a366bdc829ee1a25a20e016c96428ff595824107e0e493a8bde26cd3459e \
    https://buildbot.libretro.com/nightly/linux/aarch64/latest/mame2010_libretro.so.zip
fetch mame2010_libretro.info b395d03562a65355017acb62bf8516e166e0e89b1d3e2dea00b0f487f4d54bc5 \
    https://raw.githubusercontent.com/libretro/libretro-core-info/eac3a2784d428444aa2bd472039b5c5540141af1/mame2010_libretro.info
fetch mame2010.LICENSE 21d996a1cfcfebbb3a8003df5b64b0749c82d9c89ca8967131eaca5b1e1953eb \
    https://raw.githubusercontent.com/libretro/mame2010-libretro/9c8fd0918d20fabcd0d9697a3b7adc92a46b1628/docs/license.txt

unzip -p "$destination/mame2010_libretro.so.zip" mame2010_libretro.so > "$work/mame2010_libretro.so"
mv "$work/mame2010_libretro.so" "$destination/mame2010_libretro.so"
