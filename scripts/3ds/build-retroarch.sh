#!/bin/bash
set -euo pipefail
source=$1
destination=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

rsync -a --exclude=.git --exclude=obj-unix --exclude=retroarch --exclude='*.o' "$source/" "$work/"
cd "$work"
python3 - <<'PY'
from pathlib import Path

path = Path("gfx/drivers/vulkan.c")
source = path.read_text()
include = "#include <stdint.h>\n"
anchor = "   /* Fast toggle shader filter chain logic */\n"
callback = """#ifdef HAVE_MENU
   static void (*report_menu)(bool);
   static bool menu_hook_checked;
   if (!menu_hook_checked)
   {
      report_menu = dlsym(RTLD_DEFAULT, "plumos_rgds_3ds_set_menu");
      menu_hook_checked = true;
   }
   if (report_menu)
      report_menu(menu_is_alive);
#endif

"""
assert source.count(include) == source.count(anchor) == 1
path.write_text(source.replace(include, include + "#include <dlfcn.h>\n")
                .replace(anchor, callback + anchor))
PY
./configure --prefix=/usr \
    --disable-x11 --disable-wayland --disable-opengl --disable-opengl1 \
    --disable-opengl_core --disable-opengles --enable-kms --enable-plain_drm \
    --enable-rgui --disable-xmb --disable-ozone --enable-freetype \
    --disable-sdl --disable-sdl2 --enable-alsa --enable-udev \
    --disable-pulse --disable-jack --disable-oss --enable-vulkan --enable-vulkan_display \
    --disable-ffmpeg --disable-networking
grep -qx 'HAVE_VULKAN = 1' config.mk
grep -qx 'HAVE_VULKAN_DISPLAY = 1' config.mk
make -j"${JOBS:-6}"
install -m755 retroarch "$destination"
strip --strip-unneeded "$destination"
