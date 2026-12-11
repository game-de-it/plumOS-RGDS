#!/bin/bash
set -euo pipefail

project=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp -a "$1/." "$work/"
python3 "$project/scripts/ppsspp/label-frontend.py" "$work"
sed -i 's/strcmp(pyxel_profile, "rk3566")/strcmp(pyxel_profile, "rgds")/' "$work/plumos_text_ui.c"
patch -d "$work" -p1 < "$project/scripts/performance/launch.patch"
cc -std=gnu99 -O2 -D_GNU_SOURCE "$work/plumos_text_ui.c" -o "$2"
