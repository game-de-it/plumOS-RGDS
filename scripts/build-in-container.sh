#!/bin/bash
set -euo pipefail
work=$(mktemp -d /out/.build.XXXXXXXX)
trap 'rm -rf "$work"' EXIT
root=$work/root
payload=$root/usr/lib/plumos-rgds
frontend=$payload/frontend
version=$(cat /project/VERSION)
artifact=plumOS-RGDS-v$version.img
mkdir -p "$root"/{dev,etc,proc,run,storage/user,sys,tmp,usr/bin,usr/sbin,usr/lib,usr/share,var}
chmod 1777 "$root/tmp"
for directory in bin sbin lib; do ln -s "usr/$directory" "$root/$directory"; done

if [ -d /inputs/frontend ]; then
    mkdir -p "$frontend"
    cp -a /inputs/frontend/. "$frontend/"
    adb_source=/inputs/adbd
else
    mcopy -i /reference.img@@16777216 ::SYSTEM "$work/ref.squashfs"
    unsquashfs -no-progress -d "$work/ref" "$work/ref.squashfs" \
        usr/lib/plumos-353m/frontend usr/lib/plumos-353m/adbd
    reference_frontend=$work/ref/usr/lib/plumos-353m/frontend
    python3 /project/scripts/prepare-frontend.py "$reference_frontend" "$frontend"
    adb_source=$work/ref/usr/lib/plumos-353m/adbd
fi
cp -a /project/rootfs/. "$root/"
chmod 0600 "$root/etc/shadow"
install -m755 "$adb_source" "$payload/adbd"
install -m755 /bin/busybox "$root/bin/busybox"
while read -r applet; do
    case "$applet" in */*|'['|'[['|busybox|init|linuxrc) continue ;; esac
    ln -s busybox "$root/bin/$applet"
done < <(/bin/busybox --list)
ln -s /usr/lib/plumos-rgds/init "$root/sbin/init"

copydeps() {
    ldd "$1" | awk '
        /not found/ {print > "/dev/stderr"; missing=1}
        /=> \// {print $3}
        /^[[:space:]]*\// {print $1}
        END {exit missing}
    ' | while read -r file; do
        if ! test -e "$root$file"; then install -Dm755 "$file" "$root$file"; fi
    done
}

copybin() {
    local name=$1
    local src
    src=$(command -v "$name")
    rm -f "$root/bin/$name"
    install -m755 "$src" "$root/bin/$name"
    copydeps "$src"
}

for command in amixer blkid e2fsck findmnt lsblk mkfs.vfat partx sfdisk udevadm; do
    copybin "$command"
done
install -Dm755 /lib/systemd/systemd-udevd "$root/lib/systemd/systemd-udevd"
copydeps /lib/systemd/systemd-udevd
cp -a /lib/udev "$root/lib/"
for helper in "$root"/lib/udev/*; do
    if [ -f "$helper" ] && file "$helper" | grep -q 'dynamically linked'; then
        copydeps "$helper"
    fi
done
cp -a /usr/share/alsa "$root/usr/share/"
cp -a /usr/share/zoneinfo "$root/usr/share/"
ln -s /storage/plumos-rgds/frontend/bin/plumos-sftp-server "$root/usr/lib/sftp-server"
install -d "$root/usr/libexec"
ln -s /storage/plumos-rgds/frontend/share/rgds-network/libexec/samba "$root/usr/libexec/samba"
ln -s /usr/share/zoneinfo/Asia/Tokyo "$root/etc/localtime"
printf 'root:x:0:0:root:/storage:/bin/sh\naudio:x:29:29:audio:/run:/bin/false\nnobody:x:65534:65534:nobody:/nonexistent:/bin/false\n' > "$root/etc/passwd"
printf 'root:x:0:\naudio:x:29:\ninput:x:104:\nvideo:x:44:\nrender:x:109:\nnogroup:x:65534:\n' > "$root/etc/group"
printf 'NAME=plumOS\nID=plumos\nPRETTY_NAME=plumOS-RGDS\nVERSION_ID=%s\n' "$version" > "$root/etc/os-release"
printf 'plumos-rgds\n' > "$root/etc/hostname"
printf '127.0.0.1 localhost plumos-rgds\n::1 localhost\n' > "$root/etc/hosts"
printf 'hosts: files dns\npasswd: files\ngroup: files\n' > "$root/etc/nsswitch.conf"

mkdir "$work/source"
cp -a /reference-fe/. "$work/source/"
python3 /project/scripts/rgds-render.patch.py "$work/source"
python3 /project/scripts/menu/patch-frontend.py "$work/source"
python3 /project/scripts/ppsspp/label-frontend.py "$work/source"
patch -d "$work/source" -p1 < /project/scripts/menu/core-menu-marquee.patch
flags=(-std=gnu99 -D_GNU_SOURCE -O2 -DPLUMOS_ENABLE_FBDEV_RENDERER=1
    -DPLUMOS_FBDEV_ENABLE_DRM=1 -DPLUMOS_FBDEV_ENABLE_PNG=1 -DPLUMOS_FBDEV_ENABLE_FREETYPE=1)
read -r -a cflags <<< "$(pkg-config --cflags libpng freetype2 libdrm)"
read -r -a libs <<< "$(pkg-config --libs libpng freetype2 libdrm)"
cc "${flags[@]}" "${cflags[@]}" "$work/source/plumos_controller_ui.c" "${libs[@]}" -lm \
    -o "$frontend/bin/plumos-controller-ui"
cc -std=gnu99 -O2 -D_GNU_SOURCE "$work/source/plumos_library_scan.c" -o "$frontend/bin/plumos-library-scan"
cc "${flags[@]}" "${cflags[@]}" -I "$work/source" /project/scripts/splash.c "${libs[@]}" -lm \
    -o "$payload/splash"
cc -O2 -Wall -Wextra -Werror /project/scripts/clear-lower-logo.c $(pkg-config --cflags --libs libdrm) \
    -o "$payload/clear-lower-logo"
cc -O2 -static /power.c -o "$payload/power"
mkdir "$work/pico-source"
rsync -a --exclude='*.o' --exclude=picoarch /reference-pico/ "$work/pico-source/"
python3 /project/scripts/rgds-input.py "$work/pico-source"
make -C "$work/pico-source" -j8 platform=v90s picoarch
install -m755 "$work/pico-source/picoarch" "$frontend/picoarch/bin/picoarch"
if [ -n "${reference_frontend:-}" ]; then
    bash /project/scripts/pack-emulator-runtime.sh "$reference_frontend" "$frontend" \
        /reference-fe /out/inputs/melonds /reference-retroarch /out/inputs/numero/numero-*.tar.gz \
        /out/inputs/nds /out/inputs/pirry-rgds \
        "$payload/emulators.squashfs"
fi
python3 /project/scripts/make-probe-rom.py "$payload/rgds-probe.nes"
cp /reference-assets/{boot-splash,provision-start,provision-error}.xrgb "$payload/"

for executable in "$frontend"/bin/{plumos-controller-ui,plumos-library-scan,plumos-text-ui,plumos-frontend,retroarch} \
                  "$frontend"/picoarch/bin/picoarch "$frontend"/cores/*_libretro.so; do
    copydeps "$executable"
done
copydeps "$payload/splash"
# SDL and ALSA can load these entry points with dlopen rather than a DT_NEEDED edge.
copydeps /usr/lib/aarch64-linux-gnu/libasound.so.2
copydeps /usr/lib/aarch64-linux-gnu/libSDL2-2.0.so.0

test -x "$root/sbin/init" || test -L "$root/sbin/init"
for script in "$payload"/{init,init-audio,start-fe,provision,adb-service,start-adb} "$frontend"/bin/*launch "$frontend"/bin/plumos-safe-shutdown; do
    chroot "$root" /bin/sh -n "${script#"$root"}"
done
base=/usr/lib/plumos-rgds/frontend
chroot "$root" "$base/bin/plumos-controller-ui" --help
chroot "$root" "$base/bin/retroarch" --version
prg=/usr/lib/plumos-rgds/rgds-probe.nes
cc -O2 -I "$work/pico-source/libretro-common/include" /project/scripts/core-smoke.c -ldl -o "$root/tmp/core-smoke"
for core in quicknes fceumm 2048; do
    rom=("$prg")
    if [ "$core" = 2048 ]; then rom=(); fi
    chroot "$root" /tmp/core-smoke "$base/cores/${core}_libretro.so" "${rom[@]}"
done
rm -f "$root/tmp/core-smoke" "$root/tmp/2048.srm"

# Verify that the catalog scanner can index the included ROM in a new Runtime.
test_state=$root/tmp/check
mkdir -p "$test_state/home" "$test_state/user/Roms/nes" "$test_state/user/Images" "$test_state/user/BIOS"
cp "$payload/rgds-probe.nes" "$test_state/user/Roms/nes/plumOS RGDS Test.nes"
chroot "$root" /bin/busybox env HOME=/tmp/check/home PLUMOS_ROOT=/tmp/check/frontend \
    PLUMOS_SDCARD_ROOT=/tmp/check/user PLUMOS_RUNTIME_ROOT=/tmp/check \
    PLUMOS_ROM_ROOT=/tmp/check/user/Roms PLUMOS_IMAGE_ROOT=/tmp/check/user/Images \
    /usr/lib/plumos-rgds/start-fe --prepare
chroot "$root" /bin/busybox env HOME=/tmp/check/home PLUMOS_ROOT=/tmp/check/frontend \
    PLUMOS_SDCARD_ROOT=/tmp/check/user PLUMOS_RUNTIME_ROOT=/tmp/check \
    PLUMOS_ROM_ROOT=/tmp/check/user/Roms PLUMOS_IMAGE_ROOT=/tmp/check/user/Images \
    "$base/bin/plumos-library-scan" --defer-thumbnails
grep -Rq 'plumOS RGDS Test' "$test_state/frontend/state"
chroot "$root" /bin/busybox env HOME=/tmp/check/home PLUMOS_ROOT=/tmp/check/frontend \
    PLUMOS_SDCARD_ROOT=/tmp/check/user PLUMOS_RUNTIME_ROOT=/tmp/check \
    PLUMOS_ROM_ROOT=/tmp/check/user/Roms PLUMOS_IMAGE_ROOT=/tmp/check/user/Images \
    "$base/bin/plumos-controller-ui" --renderer text --once --no-clear > "$work/frontend-smoke.log"
grep -Eq 'NES|2048' "$work/frontend-smoke.log"
rm -rf "$test_state"

bash /project/scripts/pack-image.sh "$root" "$work" "$version" /stock.img.gz /out
