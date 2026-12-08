#!/bin/bash
set -euo pipefail

reference=$1
destination=$2
source="$reference/prototype/emulators"
revision=b50948b36ebe3f89e938a4bc05e2e9ff27a11565
if [ -x "$destination/yabasanshiro-pirry" ] &&
   [ "$(cat "$destination/SOURCE_COMMIT" 2>/dev/null)" = "$revision" ] &&
   [ -f "$destination/RGDS_MENU_AB" ]; then
    exit 0
fi

mkdir -p "$destination"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$source"/yabasanshiro-pirry-{vdp1-readback,sprite-color-window,fit-drawable}.patch "$work/"
python3 - "$source/build-yabasanshiro-pirry.sh" "$work/build.sh" <<'PY'
from pathlib import Path
import sys

reference, runner = map(Path, sys.argv[1:])
text = reference.read_text()
anchor = "flags='-O3 -mcpu=cortex-a55"
if text.count(anchor) != 1:
    raise ValueError("Pirry build recipe changed")
patch = """input=source/yabause/src/retro_arena/InputManager.cpp
grep -Fq 'int g_menu_confirm_btn = 1;' "$input"
grep -Fq 'int g_menu_back_btn = 0;' "$input"
sed -i -e 's/int g_menu_confirm_btn = 1;/int g_menu_confirm_btn = 0;/' \\
       -e 's/int g_menu_back_btn = 0;/int g_menu_back_btn = 1;/' "$input"
"""
runner.write_text(text.replace(anchor, patch + "\n" + anchor, 1))
PY
bash "$work/build.sh" "$work/compiled"
test "$(cat "$work/compiled/SOURCE_COMMIT")" = "$revision"
install -m755 "$work/compiled/yabasanshiro-pirry" "$destination/yabasanshiro-pirry"
install -m644 "$work/compiled/SOURCE_COMMIT" "$destination/SOURCE_COMMIT"
touch "$destination/RGDS_MENU_AB"
