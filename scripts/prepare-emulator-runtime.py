#!/usr/bin/env python3
"""Stage the reference emulator catalog with RGDS video, input and audio settings."""
import json
from pathlib import Path
import re
import shutil
import sys

reference, base, melonds, target = map(Path, sys.argv[1:])
for name in ("apps", "bin", "components", "cores", "config/frontend", "emulator",
             "factory-defaults", "fonts", "frontend", "info", "lib", "licenses",
             "picoarch", "retroarch", "share", "themes", "LICENSE"):
    src = reference / name
    dst = target / name
    if src.is_dir():
        shutil.copytree(src, dst, symlinks=True)
    elif src.is_file():
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)

for name in ("plumos-mount-sd2", "plumos-sd2-repair", "plumos-storage-health",
             "plumos-storage-health-core", "plumos-factory-reset", "plumos-system-update",
             "plumos-network-control", "plumos-network-services", "plumos-volume-control",
             "plumos-volume-keys", "plumos-wifi-control", "plumos-wifi-dhcp",
             "plumos-rk3566-audio-route"):
    (target / "bin" / name).unlink(missing_ok=True)

state = "/storage/plumos-rgds/frontend"
run = "/run/plumos-rgds"
def adapt(text):
    text = text.replace("/storage/plumos-rk3566/frontend", state)
    text = re.sub(r"/storage/plumos(?:-353m)?(?![-\w])", state, text)
    text = re.sub(r"/run/plumos(?![-\w])", run, text)
    return (text.replace("/usr/lib/plumos-353m/standalone-menu-chord",
                         "$PLUMOS_ROOT/bin/plumos-standalone-menu-chord")
                .replace("plumos-353m", "plumos-rgds")
                .replace("plumos-rk3566", "plumos-rgds")
                .replace("RK3566", "RGDS")
                .replace("rk3566", "rgds"))

for file in sorted(target.rglob("*"), key=lambda p: -len(p.parts)):
    if file.is_symlink():
        link = file.readlink()
        migrated = adapt(str(link))
        if migrated != str(link):
            file.unlink()
            file.symlink_to(migrated)
    elif file.is_file() and file.stat().st_size < 2 * 1024 * 1024:
        with file.open("rb") as handle:
            magic = handle.read(3)
        if magic.startswith(b"#!") or file.suffix in {".json", ".cfg", ".sh", ".ini", ".conf", ".toml"}:
            try:
                old = file.read_text()
            except UnicodeDecodeError:
                continue
            new = adapt(old)
            if new != old:
                file.write_text(new)
    if "rk3566" in file.name.lower():
        file.rename(file.with_name(re.sub("rk3566", "rgds", file.name, flags=re.I)))

for name in ("bin/plumos-controller-ui", "bin/plumos-library-scan",
             "bin/plumos-text-ui", "bin/plumos-frontend", "bin/plumos-safe-shutdown",
             "bin/plumos-audio-output", "bin/plumos-picoarch-launch",
             "picoarch/bin/picoarch"):
    shutil.copy2(base / name, target / name)
    (target / name).chmod(0o755)
shutil.copy2(base/"factory-defaults/system/settings.json",
             target/"factory-defaults/system/settings.json")
shutil.copy2(melonds/"melonds_libretro.so", target/"cores/melonds_libretro.so")
shutil.copy2(melonds/"melonds_libretro.info", target/"info/melonds_libretro.info")
shutil.copy2(melonds/"melonds.LICENSE", target/"licenses/melonds.LICENSE")

# The RGDS PicoArch build uses the native evdev button numbering.
config = target / "factory-defaults/retroarch/retroarch-rgds.cfg"
values = {
    "video_driver": "drm", "video_context_driver": "", "video_threaded": "true",
    "video_allow_rotate": "false", "video_shader_enable": "false", "aspect_ratio_index": "22",
    "audio_driver": "alsa", "audio_device": "plumos_output", "audio_latency": "96",
    "input_driver": "udev", "input_joypad_driver": "udev",
    "input_enable_hotkey_btn": "nul", "input_enable_hotkey": "nul",
    "input_exit_emulator_btn": "nul", "input_quit_gamepad_combo": "4", "quit_press_twice": "false",
    "input_menu_toggle_btn": "8", "menu_driver": "rgui", "rgui_extended_ascii": "true",
    "config_save_on_exit": "false", "core_info_cache_enable": "false",
    "core_info_savestate_bypass": "false", "system_directory": "/storage/user/BIOS",
    "assets_directory": f"{state}/retroarch/assets",
    "libretro_directory": f"{state}/cores", "libretro_info_path": f"{state}/info",
    "joypad_autoconfig_dir": f"{state}/factory-defaults/retroarch/autoconfig",
}
buttons = {"a": "0", "b": "1", "x": "3", "y": "2", "l": "4", "r": "5",
           "select": "6", "start": "7", "up": "h0up", "down": "h0down",
           "left": "h0left", "right": "h0right", "l2": "9", "r2": "10"}
values.update({f'input_player1_{button}_btn': binding for button,binding in buttons.items()})
config.write_text("".join(f'{key} = "{value}"\n' for key,value in values.items()))

launcher = target / "bin/plumos-retroarch-launch"
text = launcher.read_text().replace('GAMEGEAR_LCD_PRESET:-full', 'GAMEGEAR_LCD_PRESET:-off')
melonds_launch = (Path(__file__).resolve().parent / "retroarch/melonds-launch.inc").read_text()
anchor = '            *)\n                echo \'ROM content must be a regular file\''
assert anchor in text
text = text.replace(anchor, '''            scummvm)
                marker=
                for candidate in "$rom"/*.[Ss][Cc][Uu][Mm][Mm][Vv][Mm]; do
                    [ -f "$candidate" ] || continue
                    resolved=$("$BB" readlink -f "$candidate")
                    case "$resolved" in "$rom"/*) marker=$resolved; break ;; esac
                done
                if [ -z "$marker" ]; then
                    echo 'ScummVM game directory is missing a .scummvm launch file' >&2
                    exit 1
                fi
                rom=$marker
                ;;
''' + anchor)
text = text.replace(
    "    *:gpsp:*|\\\n    *:mednafen_pce:*|\\\n    *:fbneo:*|\\\n    *:mednafen_vb:*|\\\n"
    "    *:mame2000:*|\\\n    *:mame2003_plus:*|\\\n    *:scummvm:*|\\\n"
    "    *:potator:*|\\\n    *:puae:*|\\\n    *:km_puae_xtreme_amped:*|\\\n", "    ")
anchor = 'retroarch_pid=\nsession_config='
assert anchor in text
text = text.replace(anchor, '''# The FE owns the quit chord on every RGDS game session.
cat >>"$append_config" <<'RGDS_INPUT'
input_enable_hotkey_btn = "nul"
input_exit_emulator_btn = "nul"
input_quit_gamepad_combo = "4"
quit_press_twice = "false"
RGDS_INPUT
''' + melonds_launch + anchor)
launcher.write_text(text)

standalone = target / "bin/plumos-standalone-launch"
text = standalone.read_text()
start = text.index('[ "$emulator_id" = pcsx_rearmed ]')
end = text.index("# Apps can open PPSSPP", start)
text = text[:start] + '''case "$emulator_id" in
    pcsx_rearmed|yabasanshiro|yabasanshiro-pirry|mupen64plus-gliden64|drastic|ppsspp|armsx2|openbor) ;;
    *) printf 'Unsupported RGDS emulator: %s\\n' "$emulator_id" >&2; exit 2 ;;
esac

''' + text[end:]
start = text.index('    PLUMOS_DRASTIC_INPUT=\n')
end = text.index('    [ -c "$PLUMOS_DRASTIC_INPUT" ]', start)
text = text[:start] + '    PLUMOS_DRASTIC_INPUT=${PLUMOS_INPUT_EVENT:-/dev/input/event3}\n' + text[end:]
text = text.replace('RG353M gamepad', 'RGDS gamepad')
start = text.index('    "$BB" mkdir "$drastic_scratch/upper"')
end = text.index('    loader="$runtime/runtime/ld-linux-armhf.so.3"', start)
text = text[:start] + '''    # The RGDS kernel has no OverlayFS. DraStic can write beside its ELF in RAM.
    "$BB" mkdir "$drastic_scratch/root"
    "$BB" cp -a "$runtime/." "$drastic_scratch/root/"
    runtime="$drastic_scratch/root"
''' + text[end:]
text = text.replace('drastic_start=armhf-rg353m-runner', 'drastic_start=armhf-rgds-runner')
text = text.replace('        export SDL_VIDEODRIVER=NDS\n',
    '''        export SDL_VIDEODRIVER=NDS
        # The ARMHF malloc heap would otherwise sit inside the DS RAM mapping.
        export GLIBC_TUNABLES="${GLIBC_TUNABLES:+$GLIBC_TUNABLES:}glibc.malloc.mmap_threshold=0"
''')
text = text.replace('export LD_LIBRARY_PATH="$vulkan:/usr/lib/aarch64-linux-gnu:$PLUMOS_ROOT/emulator/lib:',
                    'export LD_LIBRARY_PATH="$vulkan:$PLUMOS_ROOT/emulator/lib:/usr/lib/aarch64-linux-gnu:')
text = text.replace('            unset VK_ADD_DRIVER_FILES LD_PRELOAD SDL_VIDEO_EGL_DRIVER SDL_VIDEO_GL_DRIVER\n',
    '''            unset VK_ADD_DRIVER_FILES LD_PRELOAD SDL_VIDEO_EGL_DRIVER SDL_VIDEO_GL_DRIVER
            # The Vulkan display swapchain needs the same Rockchip GBM as GLES.
            export LD_PRELOAD="$PLUMOS_ROOT/emulator/lib/libgbm.so.1"
''')
for file in (standalone, target/"bin/plumos-pyxel-launch",
             target/"emulator/standalone/mupen64plus-gliden64/plumos-mupen64plus-gliden64-launch",
             target/"bin/plumos-yabasanshiro-pirry-launch", target/"bin/plumos-armsx2-launch"):
    body = text if file == standalone else file.read_text()
    body = re.sub(r"SDL_GAMECONTROLLERCONFIG='[^']*retrogame_joypad[^']*'",
                  'SDL_GAMECONTROLLERCONFIG="$PLUMOS_SDL_GAMECONTROLLERCONFIG"', body)
    if file.name == "plumos-pyxel-launch":
        body = re.sub(r'SDL_GAMECONTROLLERCONFIG="\$\{SDL_GAMECONTROLLERCONFIG:-[^"]+\}"',
                      'SDL_GAMECONTROLLERCONFIG="$PLUMOS_SDL_GAMECONTROLLERCONFIG"', body)
    if file.name == "plumos-mupen64plus-gliden64-launch":
        body = body.replace("retrogame_joypad", "ANBERNIC-rk3568-keys")
    body = re.sub(r'(LD_LIBRARY_PATH="[^"\n]+)"', r'\1${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"', body)
    file.write_text(body)

# Preserve the alignment of string literals in the supplied ELF executables.
for name in ("retroarch", "retroarch-vulkan"):
    executable = target / "bin" / name
    binary = executable.read_bytes()
    for suffix in (b"display-contract", b"PCM", b"rotations", b"surfaces", b"recreating"):
        binary = binary.replace(b"RK3566 " + suffix, b"RGDS   " + suffix)
    executable.write_bytes(binary)

def edit(name, update):
    file = target / "config/frontend" / (name+".json")
    value = json.loads(file.read_text())
    value.pop("catalog_baseline", None)
    update(value)
    file.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n")

def catalog(value):
    for system in value["systems"]:
        key = system["id"]
        if not any(item["name"].casefold() == key for item in system["directory_aliases"]):
            system["directory_aliases"].append({"name": key, "source": "plumos", "priority": 5})
        system["default_cpu_policy"] = "schedutil"
        profiles = system["launch_profiles"]
        for profile in profiles:
            kind, component = profile.split(":", 1)
            if kind in ("picoarch","retroarch"):
                if not (target / "cores" / (component + "_libretro.so")).is_file():
                    raise ValueError(f"Missing {key} core: {profile}")
        defaults = {"nds": "retroarch:melonds", "psp": "standalone:ppsspp-gles",
                    "saturn": "retroarch:beetle_saturn"}
        if key == "nds":
            profiles.append("retroarch:melonds")
        if defaults.get(key) in profiles:
            system["default_launch_profile"] = defaults[key]

edit("systems", catalog)
for name in ("runtime-coverage", "start-menu-coverage"):
    (target / "config/frontend" / (name+".json")).unlink(missing_ok=True)
for name in ("VERSION", "COMPAT_VENDOR", "RUNTIME_ABI"):
    shutil.copy2(base / name, target / name)
