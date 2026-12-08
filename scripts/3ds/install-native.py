#!/usr/bin/env python3
"""Register the native Azahar build alongside the existing libretro profile."""

import json
from pathlib import Path
import shutil
import sys


def edit_once(text, anchor, new):
    if text.count(anchor) != 1:
        raise ValueError(f"launcher anchor changed: {anchor}")
    return text.replace(anchor, new, 1)


def install(target, bundle):
    scripts = Path(__file__).resolve().parent
    directory = target / "emulator/standalone/azahar"
    directory.mkdir(parents=True, exist_ok=True)
    shutil.copy2(bundle / "azahar-rgds", directory / "azahar-rgds")
    for script in ("plumos-3ds-performance", "plumos-azahar-launch"):
        shutil.copy2(scripts / script, target / "bin" / script)

    standalone = target / "bin/plumos-standalone-launch"
    launcher = standalone.read_text()
    launcher = edit_once(launcher, "|dsperate-malisx2|ppsspp|", "|dsperate-malisx2|azahar|ppsspp|")
    anchor = 'if [ "$emulator_id" = armsx2 ]; then\n'
    launcher = edit_once(launcher, anchor, '''if [ "$emulator_id" = azahar ]; then
    export PLUMOS_ROOT PLUMOS_RUNTIME_ROOT="$RUNTIME_ROOT"
    exec "$PLUMOS_ROOT/bin/plumos-azahar-launch" "$content"
fi

''' + anchor)
    standalone.write_text(launcher)

    retroarch = target / "bin/plumos-retroarch-launch"
    launcher = retroarch.read_text()
    anchor = 'LD_PRELOAD="$drm_preload" \\\n'
    launcher = edit_once(launcher, anchor, '''if [ "$core_id" = azahar_malisx2 ]; then
    set -- "$PLUMOS_ROOT/bin/plumos-3ds-performance" "$@"
fi
''' + anchor)
    retroarch.write_text(launcher)

    catalog = target / "config/frontend/systems.json"
    data = json.loads(catalog.read_text())
    system, = (system for system in data["systems"] if system["id"] == "3ds")
    if "standalone:azahar" not in system["launch_profiles"]:
        system["launch_profiles"].append("standalone:azahar")
    system["default_launch_profile"] = "standalone:azahar"
    catalog.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n")


if __name__ == "__main__":
    install(*map(Path, sys.argv[1:]))
