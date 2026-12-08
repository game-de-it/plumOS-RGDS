#!/usr/bin/env python3
"""Install the Azahar Vulkan core and its RGDS launcher configuration."""

import json
from pathlib import Path
import shutil
import sys


def edit_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"RetroArch launcher anchor changed: {old}")
    return text.replace(old, new, 1)


def install(target, bundle):
    name = "azahar_malisx2"
    core_name = f"{name}_libretro"
    shutil.copy2(bundle / "azahar_libretro.so", target / "cores" / f"{core_name}.so")
    shutil.copy2(bundle / "retroarch-vulkan-3ds", target / "bin/retroarch-vulkan-3ds")
    shutil.copy2(Path(__file__).with_name(f"{core_name}.info"),
                 target / "info" / f"{core_name}.info")
    support = target / "emulator/azahar"
    support.mkdir(parents=True, exist_ok=True)
    shutil.copytree(bundle / "lib", support / "lib", dirs_exist_ok=True)
    shutil.copy2(bundle / "SOURCE", support / "SOURCE")
    shutil.copy2(bundle / "LICENSE", target / "licenses/azahar-LICENSE")

    system_logos = target / "themes/default/logos/systems"
    system_logos.mkdir(parents=True, exist_ok=True)
    shutil.copy2(Path(__file__).with_name("3ds.png"), system_logos)

    launcher = target / "bin/plumos-retroarch-launch"
    text = launcher.read_text()
    text = edit_once(text, "    swanstation_malisx2) malisx2=1 ;;",
                     f"    swanstation_malisx2|{name}) malisx2=1 ;;")
    text = edit_once(text, "    *:swanstation_malisx2:*|*:flycast_malisx2:",
                     f"    *:{name}:*|*:swanstation_malisx2:*|*:flycast_malisx2:")
    text = edit_once(text, 'if [ "$system" = megadrive ] &&',
                     '''if [ "$core_id" = azahar_malisx2 ]; then
    export LD_LIBRARY_PATH="$PLUMOS_ROOT/emulator/azahar/lib:$LD_LIBRARY_PATH"
    retroarch="$PLUMOS_ROOT/bin/retroarch-vulkan-3ds"
    drm_preload="$PLUMOS_ROOT/emulator/azahar/lib/libplumos-rgds-3ds-kms.so"
    if [ ! -x "$retroarch" ] || [ ! -s "$drm_preload" ]; then
        echo 'RetroArch RGDS 3DS display runtime is missing' >&2
        exit 1
    fi
    options="$PLUMOS_ROOT/state/retroarch/$system/$core_id.opt"
    if [ ! -s "$options" ]; then
        cat >"$options.next.$$" <<'AZAHAR_OPTIONS'
citra_graphics_api = "Vulkan"
citra_use_hw_shader = "enabled"
citra_resolution_factor = "1"
citra_use_cpu_jit = "enabled"
citra_is_new_3ds = "Old 3DS"
citra_layout_option = "default"
citra_enable_touch_touchscreen = "enabled"
AZAHAR_OPTIONS
        mv -f "$options.next.$$" "$options"
    fi
    printf 'core_options_path = "%s"\\n' "$options" >>"$append_config"
    printf '%s\\n' 'global_core_options = "true"' 'game_specific_options = "false"' \\
        'core_option_category_enable = "true"' \\
        'aspect_ratio_index = "22"' >>"$append_config"
fi

if [ "$system" = megadrive ] &&''')
    launcher.write_text(text)

    catalog = target / "config/frontend/systems.json"
    document = json.loads(catalog.read_text())
    if any(system["id"] == "3ds" for system in document["systems"]):
        raise ValueError("Nintendo 3DS is already in the RGDS catalog")
    position = next(i for i, system in enumerate(document["systems"]) if system["id"] == "nds")
    profile = f"retroarch:{name}"
    document["systems"].insert(position + 1, {
        "id": "3ds",
        "display_name": "Nintendo 3DS",
        "short_name": "3DS",
        "sort_order": 156,
        "hardware": "portable",
        "enabled": True,
        "pinned": False,
        "directory_aliases": [
            {"name": "3ds", "source": "plumos", "priority": 10},
            {"name": "n3ds", "source": "rocknix", "priority": 20},
        ],
        "extensions": ["3ds", "3dsx", "app", "axf", "bcci", "bcxi", "cci", "cxi",
                       "elf", "z3dsx", "zcci", "zcxi"],
        "artwork": {"lookup": [{"root": "sdcard", "path": "Images/3ds"}]},
        "launch_profiles": [profile],
        "default_launch_profile": profile,
        "default_cpu_policy": "performance",
        "scraper": {"enabled": False, "reason": "frontend_disabled"},
    })
    catalog.write_text(json.dumps(document, ensure_ascii=False, indent=2) + "\n")


if __name__ == "__main__":
    install(*map(Path, sys.argv[1:]))
