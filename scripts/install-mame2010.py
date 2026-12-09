#!/usr/bin/env python3
"""Install the AArch64 MAME 2010 core and its separate arcade library."""

import json
from pathlib import Path
import shutil
import sys


def install(runtime, inputs):
    profile = "retroarch:mame2010"
    catalog = runtime / "config/frontend/systems.json"
    data = json.loads(catalog.read_text())
    systems = data["systems"]
    arcade = next(system for system in systems if system["id"] == "arcade")
    reference = next(system for system in systems if system["id"] == "mame2003plus")

    for folder, name in (
        ("cores", "mame2010_libretro.so"),
        ("info", "mame2010_libretro.info"),
        ("licenses", "mame2010.LICENSE"),
    ):
        shutil.copy2(inputs / name, runtime / folder / name)
    logo = Path(__file__).with_name("mame2010.png")
    logos = runtime / "themes/default/logos/systems"
    logos.mkdir(parents=True, exist_ok=True)
    shutil.copy2(logo, logos / logo.name)

    launcher = runtime / "bin/plumos-retroarch-launch"
    text = launcher.read_text()
    settings = '''\
if [ "$core_id" = mame2010 ]; then
    printf '%s\\n' 'video_allow_rotate = "true"' 'video_force_aspect = "true"' \\
        'video_vsync = "true"' 'audio_sync = "true"' >>"$append_config"
fi
'''
    anchor = 'if [ "$core_id" = mupen64plus_next_malisx2 ]; then\n'
    if settings not in text:
        if text.count(anchor) != 1:
            raise ValueError("RetroArch launcher append-config anchor changed")
        launcher.write_text(text.replace(anchor, settings + anchor, 1))

    if profile not in arcade["launch_profiles"]:
        arcade["launch_profiles"].append(profile)
    if not any(system["id"] == "mame2010" for system in systems):
        systems.insert(systems.index(reference) + 1, {
            **reference,
            "id": "mame2010",
            "display_name": "MAME 2010",
            "short_name": "MAME 2010",
            "sort_order": reference["sort_order"] + 1,
            "directory_aliases": [{"name": "mame2010", "source": "rgds", "priority": 10}],
            "extensions": ["zip"],
            "artwork": {"lookup": [{"root": "sdcard", "path": "Images/mame2010"}]},
            "launch_profiles": [profile],
            "default_launch_profile": profile,
        })
    catalog.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n")


if __name__ == "__main__":
    install(*map(Path, sys.argv[1:]))
