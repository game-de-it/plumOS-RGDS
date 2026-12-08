#!/bin/bash
set -euo pipefail
output=$1
commit=c0b07a39782feafebcde0c8ccfa91fc92732c999
mkdir -p "$output"
archive=$output/numero-$commit.tar.gz
if [ ! -s "$archive" ]; then
    curl -fLsS --retry 2 "https://codeload.github.com/nbarkhina/numero/tar.gz/$commit" -o "$archive.next"
    mv "$archive.next" "$archive"
fi
printf '%s  %s\n' 92f21abbd5ce1c715d1a4bb01b1a3048610670c693451136f28eebd7b4203b0c "$archive" |
    shasum -a 256 --check --status
