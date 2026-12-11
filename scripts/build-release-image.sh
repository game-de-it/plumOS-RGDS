#!/bin/bash
set -euo pipefail

project=$(cd "$(dirname "$0")/.." && pwd)
base=${1:?Pass an existing RGDS seed image}
runtime=${2:?Pass the verified RGDS runtime SquashFS}
stock=${3:-$HOME/Downloads/RGDS/rgds_sdcard_20261009.img.gz}
emulators=${4:-}
frontend_source=${PLUMOS_REFERENCE_FRONTEND_SOURCE:-$project/../plumOS-RK3566/output/rgb30-v022/pinned-frontend-final/source/src/frontend}
version=$(cat "$project/VERSION")
destination=${RGDS_RELEASE_OUTPUT:-$project/output}
mkdir -p "$destination"
destination=$(cd "$destination" && pwd)
for input in "$base" "$runtime" "$stock"; do test -s "$input"; done
test -s "$frontend_source/plumos_text_ui.c"
frontend_source=$(cd "$frontend_source" && pwd)
for suffix in img img.gz img.sha256; do
    test ! -e "$destination/plumOS-RGDS-v$version.$suffix"
done
mame2010=$project/output/inputs/mame2010
ftp=$project/output/inputs/rgds-ftp
bash "$project/scripts/fetch-mame2010.sh" "$mame2010"
bash "$project/scripts/menu/ftp/fetch.sh" "$ftp"

emulator_mount=()
if [ -n "$emulators" ]; then
    emulators=$(cd "$emulators" && pwd)
    for binary in retroarch retroarch-rgds retroarch-vulkan retroarch-vulkan-3ds azahar-rgds pocket-native; do
        test -x "$emulators/$binary"
    done
    emulator_mount=(-v "$emulators:/release-emulators:ro")
fi
docker run --rm -i --privileged --platform linux/arm64 --network none \
    -v "$project:/project:ro" -v "$destination:/out" \
    -v "$base:/base.img:ro" -v "$runtime:/release-runtime.squashfs:ro" \
    -v "$frontend_source:/reference-fe:ro" \
    -v "$mame2010:/mame2010:ro" \
    -v "$ftp:/ftp:ro" \
    ${emulator_mount[@]+"${emulator_mount[@]}"} \
    -v "$stock:/stock.img.gz:ro" plumos-rgds-builder:bookworm bash -s -- "$version" <<'BUILD'
set -euo pipefail
version=$1
work=$(mktemp -d /tmp/rgds-release.XXXXXXXX)
loop=
trap 'umount "$work/base" 2>/dev/null || :; if [ -n "$loop" ]; then losetup -d "$loop"; fi; rm -rf "$work"' EXIT
mkdir "$work/base" "$work/root"
sfdisk --verify /base.img
loop=$(losetup --read-only --find --show --partscan /base.img)
ln -s /bin/busybox /usr/local/bin/mdev
mdev -s
mount -o ro "${loop}p3" "$work/base"
printf '%s\n' "$(( $(blockdev --getsize64 "${loop}p3") / 1048576 ))" > "$work/rootfs-size-mib"
cp -a "$work/base/." "$work/root/"
umount "$work/base"
losetup -d "$loop"
loop=
cp -a /project/rootfs/. "$work/root/"
chmod 0600 "$work/root/etc/shadow"
ln -sfn /storage/plumos-rgds/frontend/bin/plumos-sftp-server "$work/root/usr/lib/sftp-server"
install -d "$work/root/usr/libexec"
ln -sfn /storage/plumos-rgds/frontend/share/rgds-network/libexec/samba "$work/root/usr/libexec/samba"
sed -i "s/^VERSION_ID=.*/VERSION_ID=$version/" "$work/root/etc/os-release"
payload=$work/root/usr/lib/plumos-rgds
rm -f "$payload/rgds-probe.nes"
printf '%s\n' "$version" > "$payload/frontend/VERSION"
cc -O2 -Wall -Wextra -Werror /project/scripts/clear-lower-logo.c $(pkg-config --cflags --libs libdrm) \
    -o "$payload/clear-lower-logo"
test "$(unsquashfs -cat /release-runtime.squashfs RUNTIME_ABI)" = rgds-plumos-v1
unsquashfs -no-progress -processors 4 -d "$work/runtime" /release-runtime.squashfs
if [ -d /release-emulators ]; then
    for binary in retroarch retroarch-rgds retroarch-vulkan retroarch-vulkan-3ds; do
        install -m755 "/release-emulators/$binary" "$work/runtime/bin/$binary"
    done
    install -m755 /release-emulators/azahar-rgds "$work/runtime/emulator/standalone/azahar/azahar-rgds"
    install -m755 /release-emulators/pocket-native "$work/runtime/emulator/standalone/pocket-native/pocket-native"
fi
test -x "$work/runtime/share/rgds-network/libexec/samba/samba-dcerpcd"
test -x "$work/runtime/share/rgds-network/libexec/samba/rpcd_classic"
bash /project/scripts/menu/ftp/build.sh /ftp/busybox-1.36.1.tar.bz2 "$work/runtime/share/rgds-network"
install -m 755 /project/scripts/menu/runtime/plumos-network-services "$work/runtime/bin/plumos-network-services"
python3 /project/scripts/install-mame2010.py "$work/runtime" /mame2010
python3 /project/scripts/apply-core-defaults.py "$work/runtime"
python3 /project/scripts/retroarch/install-menu-defaults.py "$work/runtime"
python3 /project/scripts/retroarch/install-hotkey-policy.py "$work/runtime"
if ! LC_ALL=C grep -aFq PlumosTexelCoverageRadius "$work/runtime/bin/retroarch"; then
    echo 'RetroArch is missing the fractional-scaling shader. Supply the rebuilt binaries.' >&2
    exit 1
fi
python3 /project/scripts/retroarch/install-scaling-defaults.py "$work/runtime"
sh /project/scripts/install-input-profiles.sh "$work/runtime"
bash /project/scripts/menu/install-pyxel-audio.sh "$work/runtime"
test -x "$work/runtime/emulator/standalone/ppsspp-2.0/bin/PPSSPPSDL"
(cd "$work/runtime/emulator/standalone/ppsspp-2.0" && sha256sum -c SHA256SUMS)
python3 /project/scripts/menu/patch-update-help.py "$work/runtime"
install -m 755 /project/scripts/menu/runtime/plumos-system-update "$work/runtime/bin/plumos-system-update"
if [[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    bash /project/scripts/clean-release-runtime.sh "$work/runtime"
fi
bash /project/scripts/performance/build-text-ui.sh /reference-fe "$work/runtime/bin/plumos-text-ui"
python3 /project/scripts/performance/install-runtime.py "$work/runtime"
printf '%s\n' "$version" > "$work/runtime/VERSION"
test "$(readlink "$work/root/sbin/init")" = /usr/lib/plumos-rgds/init
mksquashfs "$work/runtime" "$work/factory.squashfs" -noappend -all-root -no-xattrs \
    -no-progress -comp xz -b 524288 -processors 6
mv "$work/factory.squashfs" "$payload/emulators.squashfs"
bash /project/scripts/pack-image.sh "$work/root" "$work" "$version" /stock.img.gz /out
BUILD
