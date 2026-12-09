#!/bin/sh
set -eu

project=$(cd "$(dirname "$0")/.." && pwd)
runtime=${1:?Pass the staged RGDS emulator runtime}
profile=ANBERNIC-rk3568-keys.cfg
autoconfig=$runtime/factory-defaults/retroarch/autoconfig/udev
install -d "$autoconfig"
install -m 644 "$project/rootfs/usr/lib/plumos-rgds/frontend/share/retroarch/autoconfig/udev/$profile" \
    "$autoconfig/$profile"

ini=$runtime/emulator/standalone/mupen64plus-gliden64/InputAutoCfg.ini
test -s "$ini"
if ! grep -Fqx '[ANBERNIC-rk3568-keys]' "$ini"; then
    printf '\n' >>"$ini"
    cat "$project/scripts/retroarch/mupen64plus-rgds.ini" >>"$ini"
fi

install -m 755 "$project/scripts/saturn/yabasanshiro-keymap.sh" "$runtime/share/runtime/"
install -m 644 "$project/scripts/saturn/keymapv2-rgds.json" \
    "$runtime/factory-defaults/standalone/yabasanshiro/"

pcsx=$runtime/factory-defaults/standalone/pcsx_rearmed
if [ ! -e "$pcsx/pcsx.cfg.pre-rgds-analog" ]; then
    cp "$pcsx/pcsx.cfg" "$pcsx/pcsx.cfg.pre-rgds-analog"
    printf '\n' >>"$pcsx/pcsx.cfg"
    cat "$project/scripts/retroarch/pcsx-rgds-analog.cfg" >>"$pcsx/pcsx.cfg"
fi
launcher=$runtime/bin/plumos-standalone-launch
if ! grep -Fq '${factory_config}.pre-rgds-analog' "$launcher"; then
    python3 - "$launcher" <<'PY'
from pathlib import Path
import sys

launcher = Path(sys.argv[1])
script = launcher.read_text()
start = script.index('active_config="$profile/pcsx.cfg"')
anchor = 'if [ ! -s "$active_config" ]; then'
before = script.index(anchor, start)
replacement = '''# Add the default stick bindings only to an unmodified stock profile.
if [ ! -s "$active_config" ] ||
   "$BB" cmp -s "${factory_config}.pre-rgds-analog" "$active_config"; then'''
launcher.write_text(script[:before] + script[before:].replace(anchor, replacement, 1))
PY
fi
