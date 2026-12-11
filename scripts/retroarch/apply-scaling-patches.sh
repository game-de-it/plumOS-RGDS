#!/bin/sh
set -eu

patches=$(cd "$(dirname "$0")" && pwd)
for patch in drm-blit drm-fractional gles-fractional; do
    patch -d "$1" -p1 <"$patches/$patch.patch"
done
