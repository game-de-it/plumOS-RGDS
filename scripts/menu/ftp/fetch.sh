#!/bin/bash
set -euo pipefail

output=$1
archive=$output/busybox-1.36.1.tar.bz2
mkdir -p "$output"
if [ ! -s "$archive" ]; then
    curl -fLsS --retry 2 "https://busybox.net/downloads/busybox-1.36.1.tar.bz2" -o "$archive.next"
    mv "$archive.next" "$archive"
fi
printf '%s  %s\n' b8cc24c9574d809e7279c3be349795c5d5ceb6fdf19ca709f80cde50e47de314 "$archive" |
    shasum -a 256 --check --status
