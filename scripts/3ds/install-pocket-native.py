#!/usr/bin/env python3
"""Install the tested GLES build and make its launcher the 3DS default."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil

PROFILE = "standalone:pocket-native"
MARIO = "0004000000030600"

DEVICE_SETTINGS = """\
resolution = 1.0
aspect = "Integer"
smooth = false
rotation = "Off"
frame_cap = 60
interpolate_to = 0
right_stick = "CStick"
show_clock = false
show_fps = false
show_building = true
show_saving = false
"""

GAME_SETTINGS = """\
language = 0
region = 0
frame_cap = 60

[advanced]
skip_bottom = false
skip_right_eye = true
frame_skip = 0
shown_only = false
background_shaders = false
stand_ins = false
"""


def install(runtime, source, rom, driver_source):
    standalone = runtime / "bin/plumos-standalone-launch"
    content = standalone.read_text()
    allowed = "|dsperate-malisx2|azahar|"
    existing = f"{allowed}pocket-native|"
    anchor = 'if [ "$emulator_id" = azahar ]; then\n'
    route = """\
if [ "$emulator_id" = pocket-native ]; then
    export PLUMOS_ROOT PLUMOS_RUNTIME_ROOT="$RUNTIME_ROOT"
    exec "$PLUMOS_ROOT/bin/plumos-pocket-native-launch" "$content"
fi

"""
    if existing not in content:
        if content.count(allowed) != 1 or content.count(anchor) != 1:
            raise ValueError("Pocket Native standalone launch anchors changed")
        content = content.replace(allowed, existing, 1).replace(anchor, route + anchor, 1)

    catalog = runtime / "config/frontend/systems.json"
    systems = json.loads(catalog.read_text())
    system, = (item for item in systems["systems"] if item["id"] == "3ds")

    with rom.open("rb") as stream:
        header = stream.read(65536)
    if len(header) != 65536 or header[0x100:0x104] != b"NCSD":
        raise ValueError("expected the same raw Japanese Mario Kart 7 cartridge image used to build title.so")
    # Match the title as well as the signed cartridge header's content hash.
    partition = int.from_bytes(header[0x120:0x124], "little") * 0x200
    with rom.open("rb") as stream:
        stream.seek(partition + 0x100)
        ncch = stream.read(0x20)
    if ncch[:4] != b"NCCH" or int.from_bytes(ncch[0x18:0x20], "little") != int(MARIO, 16):
        raise ValueError("expected the Japanese Mario Kart 7 title ID")

    bundle = runtime / "emulator/standalone/pocket-native"
    game = bundle / "games" / MARIO
    game.mkdir(parents=True, exist_ok=True)
    shutil.copytree(source / "games" / MARIO / "sysdata", bundle / "sysdata", dirs_exist_ok=True)
    driver = bundle / "gles"
    driver.mkdir(exist_ok=True)
    for name in ("libmali.so.1", "END_USER_LICENCE_AGREEMENT.txt"):
        shutil.copy2(driver_source / name, driver / name)
    for name in ("libgbm.so.1", "libEGL.so.1", "libGLESv2.so.2"):
        link = driver / name
        link.unlink(missing_ok=True)
        link.symlink_to("libmali.so.1")
    shutil.copy2(source / "pocket-native", bundle / "pocket-native")
    shutil.copy2(source / "games" / MARIO / "title.so", game / "title.so")
    for directory in ("vertex", "sysdata"):
        shutil.copytree(source / "games" / MARIO / directory, game / directory, dirs_exist_ok=True)
    (game / "settings.toml").write_text(GAME_SETTINGS)
    (bundle / "settings.toml").write_text(DEVICE_SETTINGS)
    (bundle / "rom-fingerprints").write_text(f"{rom.stat().st_size} {hashlib.sha256(header).hexdigest()} {MARIO}\n")
    shutil.copy2(Path(__file__).with_name("plumos-pocket-native-launch"), runtime / "bin")
    if PROFILE not in system["launch_profiles"]:
        system["launch_profiles"].append(PROFILE)
    system["default_launch_profile"] = PROFILE
    catalog.write_text(json.dumps(systems, ensure_ascii=False, indent=2) + "\n")
    standalone.write_text(content)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("runtime", "source", "rom", "driver"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    install(args.runtime, args.source, args.rom, args.driver)
