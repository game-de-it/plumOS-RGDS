#!/usr/bin/env python3
"""Select the reference plumOS frontend and its software-rendering routes."""
import json
from pathlib import Path
import shutil
import sys

source, target = map(Path, sys.argv[1:])
systems = {
    "nes": ("quicknes", "fceumm", "nestopia", "picoarch:quicknes"),
    "fds": ("fceumm",),
    "sfc": ("snes9x2005", "snes9x"),
    "gb": ("gambatte", "mgba", "picoarch:gambatte"),
    "gbc": ("gambatte", "mgba", "picoarch:gambatte"),
    "gba": ("mgba", "gpsp"),
    "megadrive": ("genesis_plus_gx", "picodrive"),
    "mastersystem": ("genesis_plus_gx",),
    "gamegear": ("genesis_plus_gx",),
    "pcengine": ("mednafen_pce_fast",),
    "psx": ("pcsx_rearmed",),
    "nds": ("melondsds", "melonds"),
    "2048": ("2048",),
    "mrboom": ("mrboom",),
}

def copy(relative):
    src, dest = source / relative, target / relative
    if not src.exists():
        return
    if src.is_dir():
        shutil.copytree(src, dest, dirs_exist_ok=True)
    else:
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dest)

def config(relative, update):
    path = target / relative
    data = json.loads(path.read_text())
    update(data)
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n")

for item in ("fonts", "themes", "factory-defaults/frontend", "factory-defaults/system",
             "config/frontend", "share/frontend-builtins", "share/frontend/lang",
             "picoarch/bin/picoarch", "licenses", "LICENSE", "bin/retroarch",
             "bin/plumos-text-ui", "bin/plumos-frontend", "retroarch/assets/rgui",
             "retroarch/assets/fonts"):
    copy(item)

for unused in ("runtime-coverage.json", "start-menu-coverage.json", "scraper-sources.tsv"):
    (target / "config/frontend" / unused).unlink(missing_ok=True)

cores = set()
for platform, profiles in tuple(systems.items()):
    available = []
    for profile in profiles:
        core = profile.split(":")[-1]
        if not (source / f"cores/{core}_libretro.so").is_file():
            continue
        if platform == "nds" and core == "melondsds":
            # The available melonDS DS build can require an OpenGL context.
            continue
        available.append(profile if ":" in profile else f"retroarch:{core}")
        cores.add(core)
    systems[platform] = available

for core in sorted(cores):
    copy(f"cores/{core}_libretro.so")
    copy(f"info/{core}_libretro.info")

def select_systems(data):
    data.pop("catalog_baseline", None)
    data["systems"] = [entry for entry in data["systems"] if systems.get(entry["id"])]
    for entry in data["systems"]:
        profiles = systems[entry["id"]]
        entry.update(launch_profiles=profiles, default_launch_profile=profiles[0],
                     default_cpu_policy="schedutil")
        entry["scraper"]["enabled"] = False

def select_menus(data):
    allowed = {"ui-settings", "help", "reboot", "shutdown"}
    for menu in data["menus"]:
        menu["entries"] = [entry for entry in menu["entries"] if entry["id"] in allowed]

config("config/frontend/systems.json", select_systems)
config("config/frontend/apps.json", lambda data: (data.pop("catalog_baseline", None), data.update(apps=[])))
config("config/frontend/menus.json", select_menus)
config("factory-defaults/system/settings.json",
       lambda data: data.update(device="rgds", model="RGDS", wifi_enabled=False, automatic_time=False))
version = (Path(__file__).resolve().parent.parent / "VERSION").read_text().strip()
(target / "VERSION").write_text(version + "\n")
(target / "COMPAT_VENDOR").write_text("plumos-rgds\n")
(target / "RUNTIME_ABI").write_text("rgds-plumos-v1\n")
