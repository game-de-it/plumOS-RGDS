#!/usr/bin/env python3
"""Install the RGDS dual-screen DS profiles in an assembled emulator runtime."""
import argparse
import json
from pathlib import Path
import shutil

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("target", type=Path)
parser.add_argument("--catalog-only", action="store_true")
args = parser.parse_args()
target = args.target
source = Path(__file__).resolve().parent

catalog = target / "config/frontend/systems.json"
document = json.loads(catalog.read_text())
nds, = (system for system in document["systems"] if system["id"] == "nds")
profiles = nds["launch_profiles"]
default_profile = "standalone:dsperate-malisx2"
for profile in ("standalone:drastic64", "standalone:dsperate", default_profile):
    if profile not in profiles:
        profiles.append(profile)
nds["default_launch_profile"] = default_profile
catalog.write_text(json.dumps(document, ensure_ascii=False, indent=2) + "\n")
if args.catalog_only:
    raise SystemExit(0)

standalone = target / "bin/plumos-standalone-launch"
body = standalone.read_text()
anchor = 'if [ "$emulator_id" = armsx2 ]; then\n'
route = '''case "$emulator_id" in
    drastic64|dsperate)
        export PLUMOS_ROOT PLUMOS_BIOS_ROOT PLUMOS_RUNTIME_ROOT="$RUNTIME_ROOT"
        exec "$PLUMOS_ROOT/bin/plumos-nds-launch" "$emulator_id" "$content"
        ;;
esac

'''
updated_route = route.replace("drastic64|dsperate)", "drastic64|dsperate|dsperate-malisx2)")
if route in body:
    body = body.replace(route, updated_route)
elif updated_route not in body:
    assert body.count(anchor) == 1
    body = body.replace(anchor, updated_route + anchor)
profiles_before = ("|drastic|ppsspp|", "|drastic|drastic64|dsperate|ppsspp|")
profiles_after = "|drastic|drastic64|dsperate|dsperate-malisx2|ppsspp|"
for old in profiles_before:
    if old in body:
        body = body.replace(old, profiles_after)
        break
assert body.count(profiles_after) == 1
standalone.write_text(body)

for name in ("plumos-nds-launch", "plumos-rgds-dsperate-menu"):
    launcher = target / "bin" / name
    shutil.copyfile(source / name, launcher)
    launcher.chmod(0o755)
for profile, name in (("drastic64", "drastic.cfg"), ("dsperate", "dsperate.ini")):
    configuration = target / "factory-defaults/standalone" / profile / name
    configuration.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source / name, configuration)
