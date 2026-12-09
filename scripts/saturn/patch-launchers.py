#!/usr/bin/env python3
"""Apply RGDS Saturn playback settings to the reference launchers."""

from pathlib import Path
import sys


def replace_once(script, old, new):
    if new in script:
        return script
    if script.count(old) != 1:
        raise SystemExit(f"Missing unique Saturn launcher section starting with {old!r}")
    return script.replace(old, new, 1)


bin_dir = Path(sys.argv[1]) / "bin"
pirry = bin_dir / "plumos-yabasanshiro-pirry-launch"
source = '. "$root/share/runtime/dmc-floor.sh"'
pirry.write_text(
    replace_once(pirry.read_text(), source, 'flock() { "$root/bin/flock" "$@"; }\n' + source)
)

standalone = bin_dir / "plumos-standalone-launch"
prefix, separator, script = standalone.read_text().partition(
    'if [ "$emulator_id" = yabasanshiro ]; then\n'
)
saturn, suffix, rest = script.partition('runtime="$PLUMOS_ROOT/emulator/standalone/pcsx_rearmed"')
if not separator or not suffix:
    raise SystemExit("Cannot locate standalone YabaSanshiro launcher")

restore = """    flock() { "$PLUMOS_ROOT/bin/flock" "$@"; }
    . "$PLUMOS_ROOT/share/runtime/dmc-floor.sh"
    restore_saturn_policy() {
        plumos_dmc_restore || echo 'YabaSanshiro: could not restore memory clock floor' >>"$log"
        restore_cpu_policy
    }
    trap restore_saturn_policy EXIT"""
saturn = replace_once(saturn, "    trap restore_cpu_policy EXIT", restore)
anchor = "    set +e\n    HOME="
saturn = replace_once(
    saturn,
    anchor,
    """    plumos_dmc_apply 1056000000 >>"$log" 2>&1 ||
        echo 'YabaSanshiro: could not set memory clock floor' >>"$log"
""" + anchor,
)
saturn = replace_once(
    saturn,
    'key "$yabasanshiro" "$@" >>"$log" 2>&1',
    'key "$yabasanshiro" "$@" >>"$log" 2>&1 8>&-',
)
saturn = replace_once(
    saturn,
    "    restore_cpu_policy\n    trap - EXIT HUP INT TERM",
    "    restore_saturn_policy\n    trap - EXIT HUP INT TERM",
)
standalone.write_text(prefix + separator + saturn + suffix + rest)
