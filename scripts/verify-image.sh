#!/bin/bash
set -euo pipefail

project=$(cd "$(dirname "$0")/.." && pwd)
version=$(cat "$project/VERSION")
seed=${1:-$project/output/plumOS-RGDS-v$version.img}
update=${2:-$project/output/rgds-pocket-native-release}
builder=plumos-rgds-builder:bookworm
test -s "$seed"
docker run --rm -i --privileged --network none --platform linux/arm64 \
    -v "$project/scripts/3ds:/project/scripts/3ds:ro" -v "$project/docs:/project/docs:ro" \
    -v "$seed:/seed.img:ro" -v "$update:/update:ro" \
    -v "$project/scripts/blank-lower-boot-logo.py:/verify-boot.py:ro" \
    "$builder" bash -s -- "$version" <<'BUILD'
set -euo pipefail
version=$1
sfdisk --verify /seed.img
cp --sparse=always /seed.img /tmp/card.img
truncate -s 8G /tmp/card.img
disk=$(losetup --find --show --partscan /tmp/card.img)
mkdir -p /mnt/system /mnt/storage /mnt/user
trap 'umount /mnt/system/run/plumos-rgds/emulators 2>/dev/null || :; umount /mnt/system/run 2>/dev/null || :; umount /mnt/system/storage/user 2>/dev/null || :; umount /mnt/system/storage 2>/dev/null || :; umount /mnt/system/proc 2>/dev/null || :; umount /mnt/system/dev 2>/dev/null || :; umount /mnt/user 2>/dev/null || :; umount /mnt/storage 2>/dev/null || :; umount /mnt/system 2>/dev/null || :; losetup -d "$disk"' EXIT
ln -s /bin/busybox /usr/local/bin/mdev
mdev -s

mount -o ro "${disk}p3" /mnt/system
mount -o rw "${disk}p4" /mnt/storage
test "$(blockdev --getsize64 "${disk}p4")" -eq 4294967296
test ! -b "${disk}p5"
for entry in '1 uboot' '2 boot' '3 rootfs' '4 storage'; do
    read -r number label <<< "$entry"
    test "$(sfdisk --part-label "$disk" "$number")" = "$label"
done
python3 /verify-boot.py --verify "${disk}p2"
test -f /mnt/storage/.plumos-rgds-seed
test "$(readlink /mnt/system/sbin/init)" = /usr/lib/plumos-rgds/init
test "$(readlink /mnt/system/etc/resolv.conf)" = /run/resolv.conf
grep -Fxq "VERSION_ID=$version" /mnt/system/etc/os-release
test "$(cat /mnt/system/usr/lib/plumos-rgds/frontend/VERSION)" = "$version"
mount -t tmpfs tmpfs /mnt/system/dev
mknod -m 0666 /mnt/system/dev/null c 1 3
chroot /mnt/system /bin/sh -se <<'COMMANDS'
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
set -- amixer awk blkid cat cp dmesg e2fsck findmnt grep head kill ln ls lsblk mdev \
    mkdir mkfifo mkfs.vfat mktemp mount mv partx ps readlink rm rmdir sed setsid sfdisk sh sleep sync \
    timeout touch tr udevadm umount wc
total=$#
for tool; do
    command -v "$tool" >/dev/null || { echo "Missing boot command: $tool" >&2; exit 1; }
done
test -x /sbin/init
test -x /usr/lib/plumos-rgds/adbd
for script in init init-audio adb-service start-adb provision start-fe; do
    /bin/sh -n "/usr/lib/plumos-rgds/$script"
done
for tool in blkid findmnt lsblk partx sfdisk udevadm; do
    "$tool" --version 2>&1 | head -n 1
done
e2fsck -V
amixer -v
/bin/busybox mount --help 2>&1 | grep -q remount
test "$(printf 'A\000B' | tr -d '\000')" = AB
test "$(setsid sh -c 'printf ready')" = ready
echo "$total boot commands present, loaders and shell paths checked in the mounted System."
COMMANDS
test ! -e /mnt/system/mnt/vendor
test ! -e /mnt/system/usr/bin/weston
runtime=/mnt/system/usr/lib/plumos-rgds/emulators.squashfs
if [ -f "$runtime" ]; then
    unsquashfs -s "$runtime" | grep -Ex 'Compression (lzo|xz)'
    test "$(unsquashfs -cat "$runtime" VERSION)" = "$version"
    test "$(unsquashfs -cat "$runtime" RUNTIME_ABI)" = rgds-plumos-v1
    unsquashfs -cat "$runtime" config/frontend/systems.json > /tmp/rgds-systems.json
    unsquashfs -ll "$runtime" > /tmp/rgds-runtime-files
    if [[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
        test_archive_files=/tmp/rgds-runtime-files
        for archive in "$runtime" /update/plumOS-RGDS-runtime.squashfs; do
            if [ "$archive" != "$runtime" ]; then
                test_archive_files=/tmp/rgds-update-files
                unsquashfs -ll "$archive" > "$test_archive_files"
            fi
            if grep -q '/standalone/pocket-native/pocket-native$' "$test_archive_files"; then
                unsquashfs -cat "$archive" emulator/standalone/pocket-native/pocket-native > /tmp/pocket-native
                python3 /project/scripts/3ds/replace-pocket-logo.py --check /tmp/pocket-native
                unsquashfs -cat "$archive" licenses/pocket-native-LICENSE | cmp - /project/docs/licenses/pocket-native-0.6.6.txt
            fi
            if grep -E '/standalone/(pocket-native/(games(/|$)|rom-fingerprints$|.*/title\.so$)|azahar/aarch64(/|$))' \
                "$test_archive_files"; then
                echo 'Public runtime contains a title-specific 3DS test profile' >&2
                exit 1
            fi
        done
    fi
    python3 - <<'CATALOG'
import json
from pathlib import Path

systems = json.loads(Path("/tmp/rgds-systems.json").read_text())["systems"]
paths = Path("/tmp/rgds-runtime-files").read_text()
for system in systems:
    profiles = system["launch_profiles"]
    assert system["default_launch_profile"] in profiles, system["id"]
    for profile in profiles:
        kind, name = profile.split(":", 1)
        if kind in {"retroarch", "picoarch"}:
            assert f"/cores/{name}_libretro.so\n" in paths, profile
assert "rk3566" not in Path("/tmp/rgds-systems.json").read_text().lower()
print(f"Emulator catalog checked: {len(systems)} systems, {sum(len(x['launch_profiles']) for x in systems)} profiles.")
CATALOG
fi
test ! -e /mnt/system/usr/lib/plumos-rgds/rgds-probe.nes

provision=/mnt/system/usr/lib/plumos-rgds/provision
"$provision" "$disk" /mnt/user /mnt/storage/plumos-rgds
test "$(blkid -p -s LABEL -o value "${disk}p5")" = PLUMOS
test -d /mnt/user/Roms/nes
test -z "$(find /mnt/user/Roms -type f -print -quit)"
test -d /mnt/user/BIOS
test -d /mnt/user/Images
test -f /mnt/storage/plumos-rgds/provision/ready
sfdisk --verify "$disk"

uuid=$(sfdisk --part-uuid "$disk" 5)
printf 'preserve this data\n' > /mnt/user/Roms/keep.txt
sync
umount /mnt/user
"$provision" "$disk" /mnt/user /mnt/storage/plumos-rgds
test "$uuid" = "$(sfdisk --part-uuid "$disk" 5)"
test "$(cat /mnt/user/Roms/keep.txt)" = 'preserve this data'
printf 'Initial setup and subsequent mounting verified on an 8 GiB image-backed SD clone.\n'

# Use the actual updater and boot preparation with the clone's two writable partitions.
mkdir -p /mnt/user/Saves/test-slot /mnt/user/Updates
printf 'preserve this state\n' > /mnt/user/Saves/test-slot/slot01.state
for suffix in squashfs sha256 sig; do
    cp "/update/plumOS-RGDS-runtime.$suffix" /mnt/user/Updates/
done
update_version=$(unsquashfs -cat /update/plumOS-RGDS-runtime.squashfs VERSION)
test "$update_version" != "$version"
update_hash=$(cut -d ' ' -f 1 /update/plumOS-RGDS-runtime.sha256)
factory_hash=$(sha256sum "$runtime" | cut -d ' ' -f 1)
umount /mnt/system/dev
mount --bind /dev /mnt/system/dev
mount --bind /proc /mnt/system/proc
mount --bind /mnt/storage /mnt/system/storage
mount --bind /mnt/user /mnt/system/storage/user
mount -t tmpfs tmpfs /mnt/system/run

chroot /mnt/system /bin/sh -se "$version" "$update_version" "$update_hash" "$factory_hash" <<'COMMANDS'
export PLUMOS_ROOT=/storage/plumos-rgds/frontend PLUMOS_RUNTIME_ROOT=/run/plumos-rgds
export PLUMOS_SDCARD_ROOT=/storage/user PLUMOS_USERDATA_ROOT=/storage/user
export PLUMOS_ROM_ROOT=/storage/user/Roms PLUMOS_IMAGE_ROOT=/storage/user/Images
version=$1
update_version=$2
update_hash=$3
factory_hash=$4
boot=/usr/lib/plumos-rgds/start-fe
active=/storage/plumos-rgds/emulators.squashfs
mounted=$PLUMOS_RUNTIME_ROOT/emulators
mkdir -p "$PLUMOS_RUNTIME_ROOT"
"$boot" --prepare
test "$(cat "$mounted/VERSION")" = "$version"
"$PLUMOS_ROOT/bin/plumos-text-ui" top --refresh > /run/rgds-fe-top
grep -q '2048' /run/rgds-fe-top
updater=$PLUMOS_ROOT/bin/plumos-system-update
inbox=$PLUMOS_USERDATA_ROOT/Updates
bundle=$inbox/plumOS-RGDS-runtime
reject_update() {
    if "$updater" request-latest > /run/rejected-update.log 2>&1; then
        echo 'Unexpectedly accepted an invalid RGDS update' >&2
        exit 1
    fi
    grep -F "$1" /run/rejected-update.log
    test ! -e "$active" && test ! -L "$active"
    test ! -e "$inbox/.installed"
}
mv "$bundle.sig" "$inbox/plumos-rk3566-runtime.sig"
reject_update 'signed RGDS runtime bundle'
mv "$inbox/plumos-rk3566-runtime.sig" "$bundle.sig"
mv "$bundle.sig" "$bundle.valid.sig"
printf 'invalid signature\n' > "$bundle.sig"
reject_update 'Invalid Ed25519 signature'
mv -f "$bundle.valid.sig" "$bundle.sig"
mv "$bundle.squashfs" "$bundle.valid.squashfs"
printf 'invalid SquashFS contents\n' > "$bundle.squashfs"
reject_update 'SHA-256 mismatch'
mv -f "$bundle.valid.squashfs" "$bundle.squashfs"
"$updater" check
"$updater" request-latest
test "$(readlink "$active")" = "/storage/user/Updates/.installed/$update_hash.squashfs"
test "$(readlink "$active.previous")" = "/storage/user/Updates/.installed/$factory_hash.squashfs"
umount "$mounted"
# A staged image can be damaged between verification and the next boot.
staged=$(readlink "$active")
mv "$staged" "$staged.valid"
printf 'damaged staged image\n' > "$staged"
"$boot" --prepare
test "$(cat "$mounted/VERSION")" = "$version"
test -L "$active"
echo 'Booted the previous runtime after detecting a damaged staged package.'
umount "$mounted"
mv -f "$staged.valid" "$staged"
"$boot" --prepare
test ! -L "$active"
test "$(sha256sum "$active" | cut -d ' ' -f 1)" = "$update_hash"
test "$(cat "$mounted/VERSION")" = "$update_version"
if "$updater" request-latest > /run/rejected-update.log 2>&1; then
    echo 'Unexpectedly restaged the installed runtime' >&2
    exit 1
fi
grep -F 'This runtime is already installed' /run/rejected-update.log
test "$(readlink "$active.previous")" = "/storage/user/Updates/.installed/$factory_hash.squashfs"
if grep -Fq 'Repaired staged %s for next boot' "$updater"; then
    printf 'damaged staged image\n' > "$staged"
    ln -sfnT "$staged" "$active"
    "$updater" request-latest > /run/repaired-update.log
    grep -F "Repaired staged $update_version for next boot" /run/repaired-update.log
    test "$(sha256sum "$staged" | cut -d ' ' -f 1)" = "$update_hash"
    test "$(readlink "$active.previous")" = "/storage/user/Updates/.installed/$factory_hash.squashfs"
fi
umount "$mounted"
# Select the updater's retained factory archive and run the same boot path.
ln -sfnT "$(readlink "$active.previous")" "$active"
"$boot" --prepare
test "$(cat "$mounted/VERSION")" = "$version"
test "$(sha256sum "$active" | cut -d ' ' -f 1)" = "$factory_hash"
echo "Signed runtime switch verified from $version to $update_version and back to $version."
COMMANDS
test "$uuid" = "$(sfdisk --part-uuid "$disk" 5)"
test "$(cat /mnt/user/Roms/keep.txt)" = 'preserve this data'
test "$(cat /mnt/user/Saves/test-slot/slot01.state)" = 'preserve this state'
test "$(blockdev --getsize64 "${disk}p4")" -eq 4294967296
echo '4 GiB storage, unchanged PLUMOS PARTUUID, ROM and state fixtures verified after both runtime switches.'
BUILD
