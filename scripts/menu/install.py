#!/usr/bin/env python3
"""Wire the RGDS menu button into the assembled runtime's launchers."""
from pathlib import Path
import sys

root = Path(sys.argv[1])


def edit(path, replacements):
    file = root / path
    text = file.read_text()
    for original, updated, count in replacements:
        if text.count(original) != count:
            raise ValueError(f"{path}: menu binding anchor changed: {original!r}")
        text = text.replace(original, updated)
    file.write_text(text)


edit("bin/plumos-standalone-launch", [
    ('        "$yabasanshiro" "$@" >>"$log"', '        "$PLUMOS_ROOT/bin/plumos-rgds-menu" key "$yabasanshiro" "$@" >>"$log"', 1),
    ('    "$pcsx" -cdfile "$content"', '    "$PLUMOS_ROOT/bin/plumos-rgds-menu" key "$pcsx" -cdfile "$content"', 1),
    ('            "$openbor"', '            "$PLUMOS_ROOT/bin/plumos-rgds-menu" pause "OpenBOR" "$openbor"', 1),
    ('--preload "$runtime/lib/libdrastic_mmap_compat.so"',
     '--preload "$runtime/lib/libdrastic_mmap_compat.so:$PLUMOS_ROOT/emulator/standalone/drastic/lib/libdrastic-rgds-input.so"', 2),
])
edit("bin/plumos-yabasanshiro-pirry-launch", [
    ('"$runtime/yabasanshiro-pirry" "$@" >>"$log"',
     '"$root/bin/plumos-rgds-menu" key "$runtime/yabasanshiro-pirry" "$@" >>"$log"', 1),
])
edit("emulator/standalone/mupen64plus-gliden64/plumos-mupen64plus-gliden64-launch", [
    ('    "$runtime/mupen64plus" "$@" "$rom"',
     '    "$root/bin/plumos-rgds-menu" pause "Mupen64Plus" "$runtime/mupen64plus" "$@" "$rom"', 1),
])
edit("bin/plumos-pyxel-launch", [
    ('"$BB" sh "$PLUMOS_ROOT/bin/plumos-python" "$@" >>"$LOG_DIR/runtime.log"',
     '"$PLUMOS_ROOT/bin/plumos-rgds-menu" pause "Pyxel" "$BB" sh "$PLUMOS_ROOT/bin/plumos-python" "$@" >>"$LOG_DIR/runtime.log"', 1),
])
edit("bin/plumos-retroarch-launch", [
    ('input_enable_hotkey_btn = "nul"\ninput_exit_emulator_btn',
     'input_enable_hotkey_btn = "nul"\ninput_enable_hotkey = "nul"\ninput_menu_toggle_btn = "8"\ninput_exit_emulator_btn', 1),
])
