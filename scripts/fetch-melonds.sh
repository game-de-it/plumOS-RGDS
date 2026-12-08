#!/bin/bash
set -euo pipefail
destination=$1
mkdir -p "$destination"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

fetch() {
    local filename=$1 expected=$2 url=$3
    if [ -s "$destination/$filename" ]; then
        printf '%s  %s\n' "$expected" "$destination/$filename" | shasum -a 256 --check --status
        return
    fi
    curl -fLsS --retry 2 "$url" -o "$work/$filename"
    printf '%s  %s\n' "$expected" "$work/$filename" | shasum -a 256 --check
    mv "$work/$filename" "$destination/$filename"
}
fetch melonds-4081e83.tar.gz 99950fba5385d03581f4416320ff1ba11f9f5675a1bfbca6605ff0e695b6c60a \
    https://codeload.github.com/libretro/melonDS/tar.gz/4081e8358e66f1ea11879560be6b813dfeaab75a
fetch melonds_libretro.info 6185bf7a56cd87a3c976b17c91b29a3a38e8956f85cc30c00fe431b7ac68333e \
    https://raw.githubusercontent.com/libretro/libretro-core-info/master/melonds_libretro.info
