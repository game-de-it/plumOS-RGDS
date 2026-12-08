#!/usr/bin/env python3
"""Restore the maintained plumOS menu to the full RGDS runtime."""
import json
from pathlib import Path
import shutil
import sys

reference, target, network = map(Path, sys.argv[1:])
source = Path(__file__).resolve().parent
ref_config = reference / "config/frontend"
config = target / "config/frontend"


def read(path):
    return json.loads(path.read_text())


def write(path, doc):
    path.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n")


shutil.copy2(ref_config / "menus.json", config)
apps = read(ref_config / "apps.json")
apps.pop("catalog_baseline", None)
apps["apps"] = [app for app in apps["apps"] if app["id"] != "sd2_repair"]
for app in apps["apps"]:
    if app.get("device_specific") == "rk3566":
        app["device_specific"] = "rgds"
    if app["id"] == "ppsspp":
        app["launch_profile"] = app["launch_profile"].replace("ppsspp --menu", "ppsspp-gles --menu")
write(config / "apps.json", apps)

scrapers = {row["id"]: row["scraper"] for row in read(ref_config / "systems.json")["systems"]
            if "scraper" in row}
systems = read(config / "systems.json")
for system in systems["systems"]:
    if system["id"] in scrapers:
        system["scraper"] = scrapers[system["id"]]
write(config / "systems.json", systems)

helpers = target / "bin"
for name in ("plumos-wifi-control", "plumos-time-sync", "plumos-factory-reset"):
    text = (reference / "bin" / name).read_text()
    text = text.replace("/storage/plumos}", "/storage/plumos-rgds/frontend}")
    text = text.replace("/run/plumos}", "/run/plumos-rgds}")
    if name == "plumos-time-sync":
        text = text.replace("BB=$PLUMOS_ROOT/network-services/bin/busybox",
                            'BB=$(dirname "$(dirname "$(readlink -f "$0")")")/share/rgds-network/bin/busybox')
    if name == "plumos-factory-reset":
        text = text.replace('    mkdir -p "$backup_base" || exit 1',
                            '    mkdir -p "$BACKUP_ROOT" || exit 1\n'
                            '    backup_base=$(mktemp -d "$BACKUP_ROOT/$stamp.XXXXXX") || exit 1')
        text = text.replace('    restore_tree ra "$FACTORY_ROOT/retroarch" "$PLUMOS_ROOT/config/retroarch"',
                            '    restore_file ra "$FACTORY_ROOT/retroarch/retroarch-rgds.cfg" \\\n'
                            '        "$PLUMOS_ROOT/config/retroarch/retroarch-rgds.cfg"')
        marker = '    return "$status"\n}\n\nstatus=0'
        assert marker in text
        text = text.replace('restore_file sa "$FACTORY_ROOT/standalone/yabasanshiro/keymapv2.json"',
                            'restore_file sa "$FACTORY_ROOT/standalone/yabasanshiro/keymapv2-rgds.json"')
        text = text.replace(marker, '''    restore_tree sa "$FACTORY_ROOT/standalone/drastic64" "$PLUMOS_ROOT/config/standalone/drastic64" || status=1
    restore_tree sa "$FACTORY_ROOT/standalone/dsperate" "$PLUMOS_ROOT/config/standalone/dsperate" || status=1
    restore_file sa "$FACTORY_ROOT/standalone/armsx2/PCSX2.ini" \\
        "$PLUMOS_ROOT/config/standalone/armsx2/PCSX2.ini" || status=1
    return "$status"
}

status=0''')
    (helpers / name).write_text(text)
    (helpers / name).chmod(0o755)
for item in (source / "runtime").iterdir():
    shutil.copy2(item, helpers / item.name)
    (helpers / item.name).chmod(0o755)

audio = helpers / "plumos-audio-output"
audio_text = audio.read_text()
audio_anchor = 'ln -sfn asound.conf "$audio/asound-armhf.conf"'
if audio_text.count(audio_anchor) != 1:
    raise ValueError("RGDS ALSA config no longer matches the PortMaster launcher")
audio.write_text(audio_text.replace(audio_anchor, audio_anchor + """
printf '%s\\n' 'backend=alsa-rk817' 'device=plumos_output' >"$audio/output.status.next.$$"
mv -f "$audio/output.status.next.$$" "$audio/output.status"
"""))

shutil.copytree(network, target / "share/rgds-network", dirs_exist_ok=True)
for name, reference_path in {
    "share/rgds-network/bin/busybox": "network-services/bin/busybox",
    "bin/plumos-fsck-fat": "storage-tools/fsck.fat",
}.items():
    origin = reference / reference_path
    if origin.is_file():
        shutil.copyfile(origin, target / name)
        (target / name).chmod(0o755)
    elif name == "bin/plumos-fsck-fat":
        shutil.copy2(network / "bin/fsck.fat", target / name)
    else:
        raise FileNotFoundError(origin)

controller = helpers / "plumos-controller-ui"
shutil.copy2(controller, helpers / "plumos-controller-ui-rgds")
shutil.copy2(source / "frontend-launch", controller)
controller.chmod(0o755)
