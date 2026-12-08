#!/bin/bash
set -euo pipefail

project=$(cd "$(dirname "$0")/.." && pwd)
version=$(cat "$project/VERSION")
seed=${1:-$project/output/plumOS-RGDS-v$version.img}
builder=plumos-rgds-adb-test:bookworm
test -s "$seed"
if ! docker image inspect "$builder" >/dev/null 2>&1; then
    docker build --platform linux/arm64 --tag "$builder" - < "$project/scripts/adb-test.Dockerfile"
fi

docker run --rm -i --network none --platform linux/arm64 -v "$seed:/seed.img:ro" "$builder" bash -s <<'BUILD'
set -euo pipefail

vm=$(mktemp -d)
root=$vm/root
mkdir -p "$root"/{bin,dev,etc,lib,modules,proc,root,run,sys,system,tmp}
cp /bin/busybox "$root/bin/"
for applet in sh awk cat chroot dmesg grep id insmod ip ls mkdir mount poweroff sed sleep tail timeout; do
    ln -s busybox "$root/bin/$applet"
done
cp /usr/bin/adb "$root/bin/adb"
ldd /usr/bin/adb | awk '/=> \// {print $3} /^[[:space:]]*\// {print $1}' |
    while read -r library; do install -D -m755 "$library" "$root$library"; done
printf 'root:x:0:0:root:/root:/bin/sh\n' > "$root/etc/passwd"
printf 'root:x:0:\n' > "$root/etc/group"

kernel=$(readlink -f /vmlinuz)
release=${kernel##*/vmlinuz-}
for module in virtio_mmio virtio_blk ext4 dummy_hcd libcomposite usb_f_fs; do
    modprobe -S "$release" --show-depends "$module"
done | awk '$1 == "insmod" && !seen[$2]++ {print $2}' |
    while read -r module_path; do
        name=${module_path##*/}
        cp "$module_path" "$root/modules/"
        printf '/modules/%s\n' "$name" >> "$root/modules/order"
    done

cat > "$root/init" <<'GUEST'
#!/bin/sh
export PATH=/bin
export HOME=/root
export ADB_LIBUSB=0

body() (
    set -e
    mount -t devtmpfs devtmpfs /dev
    mount -t proc proc /proc
    mount -t sysfs sysfs /sys
    mount -t tmpfs tmpfs /run
    mount -t tmpfs tmpfs /tmp
    mkdir -p /dev/pts
    mount -t devpts devpts /dev/pts
    ip link set lo up
    while read -r module; do insmod "$module"; done < /modules/order
    for count in 1 2 3 4 5 6 7 8 9 10; do
        [ ! -b /dev/vda3 ] || break
        sleep 0.2
    done
    mount -t ext4 -o ro /dev/vda3 /system
    for directory in dev proc sys run tmp; do
        mount --bind "/$directory" "/system/$directory"
    done
    chroot /system /usr/lib/plumos-rgds/adb-service >/run/usb-adb.log 2>&1 &
    service=$!
    adb version
    adb start-server
    if ! timeout 20 adb wait-for-device; then
        cat /run/usb-adb.log
        adb devices -l
        ls -l /dev/bus/usb/* /sys/bus/usb/devices
        cat /sys/class/udc/*/state
        cat /tmp/adb.0.log 2>/dev/null || :
        dmesg | tail -n 35
        return 1
    fi
    adb devices -l
    adb shell 'test -x /sbin/init && grep -q plumOS-RGDS /etc/os-release && id -u'
    printf 'RGDS_ADB_FIRST_CONNECTION_OK\n'
    # Disconnect/reconnect the guest gadget without replacing the kernel or client daemon.
    udc=$(cat /system/sys/kernel/config/usb_gadget/plumosrgds/UDC)
    test -n "$udc"
    printf 'disconnect\n' > "/sys/class/udc/$udc/soft_connect"
    for count in 1 2 3 4 5 6 7 8 9 10; do
        if grep -q 'worker exited' /run/usb-adb.log; then break; fi
        sleep 0.5
    done
    cat /run/usb-adb.log
    grep -q 'worker exited' /run/usb-adb.log
    timeout 20 adb wait-for-device
    adb devices -l
    adb shell 'test -x /usr/lib/plumos-rgds/adbd && printf "RGDS_ADB_SHELL_AFTER_RECONNECT_OK\n"'
    kill "$service"
    wait "$service"
    test ! -d /system/sys/kernel/config/usb_gadget/plumosrgds
    printf 'RGDS_ADB_TEST_PASS\n'
)

body
status=$?
if [ "$status" -ne 0 ]; then
    printf 'RGDS_ADB_TEST_FAILED %s\n' "$status"
    cat /run/usb-adb.log 2>/dev/null
fi
poweroff -f
GUEST
chmod 755 "$root/init"
(cd "$root" && find . -print0 | cpio -0 -o -H newc --quiet | gzip -1) > "$vm/initrd.gz"

timeout 105 qemu-system-aarch64 -machine virt,accel=tcg -cpu cortex-a57 -m 512 \
    -no-reboot -nographic -nic none -kernel "$kernel" -initrd "$vm/initrd.gz" \
    -append 'console=ttyAMA0 rdinit=/init loglevel=3 panic=-1' \
    -drive if=none,file=/seed.img,format=raw,readonly=on,id=sd \
    -device virtio-blk-device,drive=sd </dev/null | tee "$vm/boot.log"
grep -q '^RGDS_ADB_FIRST_CONNECTION_OK' "$vm/boot.log"
grep -q '^RGDS_ADB_SHELL_AFTER_RECONNECT_OK' "$vm/boot.log"
grep -q '^RGDS_ADB_TEST_PASS' "$vm/boot.log"
BUILD
