#!/bin/bash
set -euo pipefail
output=$1
mkdir -p "$output"

fetch() {
    local archive=$output/$1 checksum=$2 url=$3
    if [ ! -s "$archive" ]; then
        curl -fLsS --retry 2 "$url" -o "$archive.next"
        mv "$archive.next" "$archive"
    fi
    printf '%s  %s\n' "$checksum" "$archive" | shasum -a 256 --check --status
}

fetch drastic.tar.gz b7bbeb7493bcc355619880c0929cf2709e264f0785ab709a9c305e73b1199b30 \
    https://raw.githubusercontent.com/ROCKNIX/packages/691f24bceb72228f20d41ddb4a1e76ed76a1b0b8/drastic.tar.gz
fetch superdrastic.tar.gz 81783cb2733e173d6497aa18f5bba2b66ec3cfcafe035b04b84f7679487de676 \
    https://codeload.github.com/JorreFog/SuperDrastic/tar.gz/930c4c5bb3e904557cd8cc42a01a4e27834f5ba1
fetch dsperate.tar.gz b2be9bd7d5793bca52c89acce42bbde302884b131802048ea43101ad935642e9 \
    https://codeload.github.com/beebono/DSperate/tar.gz/47057892061017ea46c0d82c4c75cfd77b3e5ca9
