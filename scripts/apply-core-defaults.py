#!/usr/bin/env python3
"""Apply the tested RGDS emulator defaults to the runtime catalog."""

import json
from pathlib import Path
import sys

defaults = {
    "atari5200": "retroarch:a5200",
    "psp": "standalone:ppsspp",
    "saturn": "standalone:yabasanshiro-pirry",
}
psp = Path(sys.argv[1]) / "emulator/standalone/ppsspp-2.0/bin/PPSSPPSDL"
if psp.is_file():
    defaults["psp"] = "standalone:ppsspp20"
config = Path(sys.argv[1]) / "config/frontend"
catalog = config / "systems.json"
document = json.loads(catalog.read_text())
systems = {system["id"]: system for system in document["systems"]}

for system_id, profile in defaults.items():
    system = systems[system_id]
    if profile not in system["launch_profiles"]:
        raise SystemExit(f"Missing {system_id} launch profile: {profile}")
    system["default_launch_profile"] = profile

catalog.write_text(json.dumps(document, ensure_ascii=False, indent=2) + "\n")

apps = config / "apps.json"
document = json.loads(apps.read_text())
entries = [app for app in document["apps"] if app["id"] != "ppsspp1204"]
index = next(i for i, app in enumerate(entries) if app["id"] == "ppsspp")
legacy = {
    **entries[index],
    "display_name": "PPSSPP 1.20.4",
    "launch_profile": "shell:$PLUMOS_ROOT/bin/plumos-standalone-launch ppsspp --menu",
}
if defaults["psp"] == "standalone:ppsspp20":
    entries[index] = {
        **entries[index],
        "display_name": "PPSSPP 2.0",
        "launch_profile": "shell:$PLUMOS_ROOT/bin/plumos-standalone-launch ppsspp20 --menu",
    }
    entries.insert(index + 1, {**legacy, "id": "ppsspp1204"})
else:
    entries[index] = legacy
document["apps"] = entries
apps.write_text(json.dumps(document, ensure_ascii=False, indent=2) + "\n")
