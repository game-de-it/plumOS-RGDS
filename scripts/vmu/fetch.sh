#!/bin/bash
set -euo pipefail

output=$1
commit=27a062f6ae532e5028e4fb54f523cc689e78146a
mkdir -p "$output"
archive=$output/vemulator-$commit.tar.gz
if [ ! -s "$archive" ]; then
    curl -fLsS --retry 2 "https://codeload.github.com/libretro/vemulator-libretro/tar.gz/$commit" -o "$archive.next"
    mv "$archive.next" "$archive"
fi
printf '%s  %s\n' 7920e7e1a82bc48107ce069596d54218c7c9d9b369134a543187be95dd7719cb "$archive" |
    shasum -a 256 --check --status
