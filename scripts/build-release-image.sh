#!/bin/bash
set -euo pipefail

project=$(cd "$(dirname "$0")/.." && pwd)
base=${1:?Pass an existing RGDS seed image}
runtime=${2:?Pass the verified RGDS runtime SquashFS}
stock=${3:-$HOME/Downloads/RGDS/rgds_sdcard_20261009.img.gz}
version=$(cat "$project/VERSION")
for input in "$base" "$runtime" "$stock"; do test -s "$input"; done
test ! -e "$project/output/plumOS-RGDS-v$version.img"

docker run --rm -i --privileged --platform linux/arm64 --network none \
    -v "$project:/project:ro" -v "$project/output:/out" \
    -v "$base:/base.img:ro" -v "$runtime:/release-runtime.squashfs:ro" \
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
sed -i "s/^VERSION_ID=.*/VERSION_ID=$version/" "$work/root/etc/os-release"
payload=$work/root/usr/lib/plumos-rgds
cc -O2 -Wall -Wextra -Werror /project/scripts/clear-lower-logo.c $(pkg-config --cflags --libs libdrm) \
    -o "$payload/clear-lower-logo"
test "$(unsquashfs -cat /release-runtime.squashfs RUNTIME_ABI)" = rgds-plumos-v1
unsquashfs -no-progress -processors 4 -d "$work/runtime" /release-runtime.squashfs
printf '%s\n' "$version" > "$work/runtime/VERSION"
test "$(readlink "$work/root/sbin/init")" = /usr/lib/plumos-rgds/init
mksquashfs "$work/runtime" "$work/factory.squashfs" -noappend -all-root -no-xattrs \
    -no-progress -comp xz -b 524288 -processors 6
mv "$work/factory.squashfs" "$payload/emulators.squashfs"
bash /project/scripts/pack-image.sh "$work/root" "$work" "$version" /stock.img.gz /out
BUILD
