#!/bin/bash
set -euo pipefail
scripts=$(cd "$(dirname "$0")" && pwd)
destination=$1
mkdir -p "$destination/lib"
temporary=$(mktemp "$destination/lib/.rgds-3ds-kms.XXXXXX")
trap 'rm -f "$temporary"' EXIT
cc -O2 -Wall -Wextra -Werror -fPIC -shared $(pkg-config --cflags libdrm) \
    "$scripts/dual-kms.c" -o "$temporary" $(pkg-config --libs libdrm) -ldl
chmod 755 "$temporary"
mv -f "$temporary" "$destination/lib/libplumos-rgds-3ds-kms.so"
