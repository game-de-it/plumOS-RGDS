#!/bin/bash
set -euo pipefail

project=$(cd "$(dirname "$0")/.." && pwd)
reference=$1
frontend_base=$2
source=$3
melonds=$4
retroarch_source=$5
numero_archive=$6
nds_archives=$7
pirry=$8
dest=$9

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
target=$work/emulators
mkdir "$target" "$work/melonds"

# The generic Linux aarch64 core is built without the ARM64 JIT.
tar -xf "$melonds/melonds-4081e83.tar.gz" --strip-components=1 -C "$work/melonds"
patch -d "$work/melonds" -p1 < "$project/scripts/melonds/rgds-software-renderer.patch"
make -C "$work/melonds" -j8 platform=unix HAVE_OPENGL=0 JIT_ARCH=aarch64 GIT_VERSION='" 4081e83"' \
    CC='gcc -mcpu=cortex-a55 -flto=4' CXX='g++ -mcpu=cortex-a55 -flto=4 -fno-semantic-interposition'
strip --strip-unneeded "$work/melonds/melonds_libretro.so"
cp "$work/melonds/LICENSE" "$work/melonds/melonds.LICENSE"
cp "$melonds/melonds_libretro.info" "$work/melonds/"
python3 "$project/scripts/prepare-emulator-runtime.py" "$reference" "$frontend_base" "$work/melonds" "$target"
python3 "$project/scripts/retroarch/install-menu-defaults.py" "$target"
python3 "$project/scripts/menu/patch-update-help.py" "$target"
install -m644 "$project/VERSION" "$target/VERSION"

mkdir "$work/retroarch" "$work/numero"
# Keep the configured reference build in an isolated tree for the RGDS DRM path.
rsync -a --exclude=.git "$retroarch_source/" "$work/retroarch/"
python3 "$project/scripts/retroarch/patch-rg-menu.py" "$work/retroarch"
sh "$project/scripts/retroarch/apply-scaling-patches.sh" "$work/retroarch"
make -C "$work/retroarch" -j8
install -m755 "$work/retroarch/retroarch" "$target/bin/retroarch"
python3 "$project/scripts/patch-retroarch-rgds.py" "$work/retroarch"
make -C "$work/retroarch" -j8
install -m755 "$work/retroarch/retroarch" "$target/bin/retroarch-rgds"

tar -xf "$numero_archive" --strip-components=1 -C "$work/numero"
python3 "$project/scripts/patch-numero-rgds.py" "$work/numero"
make -C "$work/numero" -j8 platform=unix
install -m755 "$work/numero/numero_libretro.so" "$target/cores/numero_libretro.so"
install -m644 "$work/numero/LICENSE" "$target/licenses/numero-LICENSE"

mkdir "$work/vemulator"
tar -xf /out/inputs/vmu/vemulator-27a062f6ae532e5028e4fb54f523cc689e78146a.tar.gz \
    --strip-components=1 -C "$work/vemulator"
patch -d "$work/vemulator" -p1 < "$project/scripts/vmu/continuous-audio.patch"
make -C "$work/vemulator" -j8 platform=unix GIT_VERSION=27a062f
strip --strip-unneeded "$work/vemulator/vemulator_libretro.so"
install -m755 "$work/vemulator/vemulator_libretro.so" "$target/cores/vemulator_libretro.so"
install -m644 "$work/vemulator/COPYING" "$target/licenses/vemulator-LICENSE"

# The stock DTB reports the native RGDS input device. Build the reference frontend
# with the corresponding Pyxel profile name used in the installed catalog.
bash "$project/scripts/performance/build-text-ui.sh" "$source" "$target/bin/plumos-text-ui"

cat > "$target/bin/plumos-standalone-menu-chord" <<'CHORD'
#!/bin/sh
# RGDS already exposes a dedicated Menu button.
exit 0
CHORD
chmod 755 "$target/bin/plumos-standalone-menu-chord"

install -m755 /usr/bin/flock "$target/bin/flock"
install -m755 /bin/bash "$target/bin/bash"
ln -s ../../apps/pyxel/lib/libSDL2-2.0.so.0 "$target/emulator/lib/libSDL2-2.0.so.0"
bash "$project/scripts/nds/build-runtime.sh" "$nds_archives" "$target"
python3 "$project/scripts/nds/install-launchers.py" "$target"
python3 "$project/scripts/install-mame2010.py" "$target" /out/inputs/mame2010
cc -O2 -Wall -Wextra -Werror $(pkg-config --cflags freetype2 libdrm) \
    "$project/scripts/menu/standalone.c" $(pkg-config --libs freetype2 libdrm) \
    -o "$target/bin/plumos-rgds-menu"
arm-linux-gnueabihf-gcc -O2 -Wall -Wextra -Werror -fPIC -shared \
    "$project/scripts/nds/drastic-rgds-input.c" -ldl \
    -o "$target/emulator/standalone/drastic/lib/libdrastic-rgds-input.so"
cc -O2 -Wall -Wextra -Werror $(pkg-config --cflags libdrm) \
    "$project/scripts/nds/drastic-rgds-runner.c" $(pkg-config --libs libdrm) \
    -o "$target/emulator/standalone/drastic/runner-rgds"
python3 "$project/scripts/menu/install.py" "$target"
python3 "$project/scripts/retroarch/install-hotkey-policy.py" "$target"
python3 "$project/scripts/nds/install-rgds-controls.py" "$target"
sh "$project/scripts/install-input-profiles.sh" "$target"
install -m644 "$project/scripts/saturn/rgds-input.xml" "$target/factory-defaults/standalone/yabasanshiro/"
install -m755 "$pirry/yabasanshiro-pirry" "$target/emulator/standalone/yabasanshiro-pirry/"
python3 "$project/scripts/saturn/patch-launchers.py" "$target"
for engine in armsx2 yabasanshiro; do
    engine_root=$target/emulator/standalone/$engine
    executable=$engine_root/$engine
    if [ "$engine" = armsx2 ]; then executable=$engine_root/armsx2-sdl; fi
    LD_LIBRARY_PATH="$engine_root/lib:$target/emulator/lib" ldd "$executable" |
        awk '/=> \// { print $3 }' | while read -r library; do
            case "$library" in
                "$target"/*|*/libc.so.*|*/libm.so.*|*/libpthread.so.*|*/libdl.so.*) continue ;;
            esac
            install -m644 "$library" "$target/emulator/lib/${library##*/}"
        done
done

network=/out/inputs/rgds-menu-network
python3 "$project/scripts/menu/restore-start.py" "$reference" "$target" "$network"
bash "$project/scripts/menu/install-pyxel-audio.sh" "$target"
python3 "$project/scripts/ppsspp/install.py" "$target" /ppsspp20
python3 "$project/scripts/apply-core-defaults.py" "$target"
python3 "$project/scripts/menu/patch-hardware-keys.py" \
    /reference-services/plumos_bubble_volume_keys.c "$work/hardware-keys.c"
cc -O2 -Wall -Wextra -Werror "$work/hardware-keys.c" \
    -o "$target/bin/plumos-volume-keys"
cc -O2 -Wall -Wextra -Werror $(pkg-config --cflags freetype2 libdrm) \
    "$project/scripts/menu/control-panel.c" $(pkg-config --libs freetype2 libdrm) \
    -o "$target/bin/plumos-control-panel"
python3 "$project/scripts/3ds/install.py" "$target" /out/inputs/azahar
install -m755 /out/inputs/azahar/retroarch-vulkan "$target/bin/retroarch-vulkan"
python3 "$project/scripts/3ds/install-native.py" "$target" /out/inputs/azahar
python3 "$project/scripts/performance/install-runtime.py" "$target"
python3 "$project/scripts/retroarch/install-scaling-defaults.py" "$target"

for launcher in "$target"/bin/*launch "$target/bin/plumos-audio-output"; do
    head -c 2 "$launcher" | grep -qF '#!' || continue
    bash -n "$launcher"
done

# Linux SquashFS stores matching files once, including the Mali aliases.
# The RGDS kernel supports LZO and has no SquashFS Zstandard decoder.
mksquashfs "$target" "$work/emulators.squashfs" -noappend -all-root -no-xattrs -no-progress -comp lzo -b 524288 -processors 8
mv "$work/emulators.squashfs" "$dest"
