#!/usr/bin/env python3
"""Stage the verified PPSSPP 2.0 engine alongside the existing PSP routes."""

import json
from pathlib import Path
import shutil
import subprocess
import sys

root, source = (Path(arg).resolve() for arg in sys.argv[1:])
runtime = root / "emulator/standalone/ppsspp-2.0"
revision = "30ac244e064748164c2ea4a135a597761aa1ab63"
if (source / "SOURCE_COMMIT").read_text().strip() != revision:
    raise SystemExit("Unexpected PPSSPP 2.0 source revision")
subprocess.run(["sha256sum", "-c", "SHA256SUMS"], cwd=source, check=True)
shutil.copytree(source, runtime, symlinks=True, dirs_exist_ok=True)
shutil.copy2(Path(__file__).with_name("plumos-ppsspp-2.0-launch"), runtime / "launch")
(runtime / "launch").chmod(0o755)
checksums = runtime / "SHA256SUMS"
entries = ["bin/PPSSPPSDL", "launch", *(str(path.relative_to(runtime))
           for path in sorted((runtime / "lib").iterdir()))]
checksums.write_bytes(subprocess.check_output(["sha256sum", *entries], cwd=runtime))

launcher = root / "bin/plumos-standalone-launch"
script = launcher.read_text()
if "ppsspp_version=1.20.4" not in script:
    replacements = [
        ('''ppsspp_backend=vulkan
if [ "$emulator_id" = ppsspp-gles ]; then
    emulator_id=ppsspp
    ppsspp_backend=gles2
fi''', '''ppsspp_backend=vulkan
ppsspp_version=1.20.4
case "$emulator_id" in
    ppsspp20|ppsspp20-gles) ppsspp_version=2.0 ;;
esac
case "$emulator_id" in
    ppsspp-gles|ppsspp20-gles) ppsspp_backend=gles2 ;;
esac
case "$emulator_id" in
    ppsspp20|ppsspp20-gles|ppsspp-gles) emulator_id=ppsspp ;;
esac'''),
        ('''    ppsspp_pid=""

    if [ "$ppsspp_backend" = vulkan ]; then''', '''    ppsspp_pid=""

    if [ "$ppsspp_version" = 2.0 ]; then
        runtime="$PLUMOS_ROOT/emulator/standalone/ppsspp-2.0"
        ppsspp="$runtime/bin/PPSSPPSDL"
        state_root="$PLUMOS_ROOT/state/standalone/ppsspp-2.0"
        config_root="$state_root/config"
        active_system="$config_root/ppsspp/PSP/SYSTEM"
        cache_root="$state_root/cache"
        saves="$PLUMOS_ROOT/config/standalone/ppsspp/ppsspp/PSP/SAVEDATA"
        "$BB" mkdir -p "${active_system%/*}" "$saves"
        if [ ! -e "${active_system%/*}/SAVEDATA" ] && [ ! -L "${active_system%/*}/SAVEDATA" ]; then
            "$BB" ln -s "$saves" "${active_system%/*}/SAVEDATA"
        fi
    fi

    if [ "$ppsspp_backend" = vulkan ]; then'''),
        ('''        cd "$runtime"
        export HOME="$state_root"''', '''        if [ "$ppsspp_version" = 2.0 ]; then
            export PLUMOS_ROOT PLUMOS_PPSSPP20_PROFILE="$state_root"
            if [ "$ppsspp_menu" -eq 0 ]; then
                set -- --pause-menu-exit "$content"
            else
                set --
            fi
            if [ "$ppsspp_backend" = gles2 ]; then
                set -- --gles "$@"
            fi
            exec "$runtime/launch" "$@"
        fi
        cd "$runtime"
        export HOME="$state_root"'''),
        ('''    printf 'ppsspp_start=renderer-%s content-%s\\n' \\
        "$renderer" "${content##*/}" >>"$log"''', '''    printf 'ppsspp_start=version-%s renderer-%s content-%s\\n' \\
        "$ppsspp_version" "$renderer" "${content##*/}" >>"$log"'''),
    ]
    for original, replacement in replacements:
        if script.count(original) != 1:
            raise SystemExit(f"Unexpected PPSSPP launcher layout at {original!r}")
        script = script.replace(original, replacement, 1)
    launcher.write_text(script)

catalog = root / "config/frontend/systems.json"
data = json.loads(catalog.read_text())
system = next(system for system in data["systems"] if system["id"] == "psp")
new_profiles = ["standalone:ppsspp20", "standalone:ppsspp20-gles"]
system["launch_profiles"] = new_profiles + [
    profile for profile in system["launch_profiles"] if profile not in new_profiles
]
catalog.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n")
