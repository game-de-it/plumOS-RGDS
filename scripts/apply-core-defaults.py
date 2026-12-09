#!/usr/bin/env python3
"""Apply defaults selected from RGDS hardware comparisons."""

import json
from pathlib import Path
import sys

defaults = {
    "atari5200": "retroarch:a5200",
    "saturn": "standalone:yabasanshiro-pirry",
}
catalog = Path(sys.argv[1]) / "config/frontend/systems.json"
document = json.loads(catalog.read_text())
systems = {system["id"]: system for system in document["systems"]}

for system_id, profile in defaults.items():
    system = systems[system_id]
    if profile not in system["launch_profiles"]:
        raise SystemExit(f"Missing {system_id} launch profile: {profile}")
    system["default_launch_profile"] = profile

catalog.write_text(json.dumps(document, ensure_ascii=False, indent=2) + "\n")
