#!/bin/bash
set -euo pipefail

project=$(cd "$(dirname "$0")/../.." && pwd)
release=${RGDS_POCKET_RELEASE_DIR:-$project/output/rgds-pocket-native-release}
base="$project/output/rgds-3ds-60hz"
pocket="$project/output/rgds-pocket-native"
ftp="$project/output/inputs/rgds-ftp"
reference=${RGDS_FRONTEND_SOURCE:-$project/../plumOS-RK3566/output/rgb30-v022/pinned-frontend-final/source/src}
docker_bin=${RGDS_BUILD_DOCKER:-docker}
mkdir -p "$release"
bash "$project/scripts/menu/ftp/fetch.sh" "$ftp"

"$docker_bin" run --rm --network none \
    -v "$release:/package" -v "$base:/base:ro" -v "$pocket/bundle:/bundle:ro" \
    -v "$project/output/inputs/pirry-rgds:/pirry:ro" \
    -v "$ftp:/ftp:ro" \
    -v "$pocket/rocknix-g29p1:/gles:ro" -v "$pocket/private-roms/kart.3ds:/kart.3ds:ro" \
    -v "$project/scripts/3ds:/scripts:ro" -v "$project/VERSION:/release-version:ro" \
    -v "$project/scripts:/project-scripts:ro" -v "$reference:/reference:ro" \
    -v "$project/output/rgds-update-signing:/signing:ro" plumos-rgds-network:bookworm bash -euc '
    package=plumOS-RGDS-runtime
    previous_sha=$(cut -d" " -f1 "/base/$package.sha256")
    printf "%s  %s\n" "$previous_sha" "/base/$package.squashfs" | sha256sum -c -
    image=/tmp/runtime
    unsquashfs -no-progress -processors 4 -d "$image" "/base/$package.squashfs"
    installed_key="$image/share/rgds-network/update-ed25519.pem"
    openssl pkey -in /signing/ed25519.pem -pubout -out /tmp/runtime-public.pem
    cmp "$installed_key" /tmp/runtime-public.pem
    test "$(cat "$image/VERSION")" = 0.1.0-test37
    test "$(cat "$image/RUNTIME_ABI")" = rgds-plumos-v1
    printf "%s  %s\n" 02d42b4a49007d8b99865653105783034df9adbd502ccef035038a0c3756c027 /gles/libmali.so.1 | sha256sum -c -
    python3 /scripts/install-pocket-native.py "$image" /bundle /kart.3ds /gles
    python3 /project-scripts/nds/install-launchers.py "$image" --catalog-only
    python3 /project-scripts/apply-core-defaults.py "$image"
    python3 /project-scripts/saturn/patch-launchers.py "$image"
    patch_checksum=$(sha256sum /project-scripts/saturn/pirry-sh2-input-capture.patch)
    test "$(cat /pirry/SH2_CAPTURE_PATCH)" = "${patch_checksum%% *}"
    patch_checksum=$(sha256sum /project-scripts/saturn/pirry-cdda-track-type.patch)
    test "$(cat /pirry/CDDA_TRACK_PATCH)" = "${patch_checksum%% *}"
    install -m755 /pirry/yabasanshiro-pirry "$image/emulator/standalone/yabasanshiro-pirry/"
    install -Dm 644 /scripts/3ds.png "$image/themes/default/logos/systems/3ds.png"
    cp -a /reference/frontend /tmp/frontend
    python3 /project-scripts/rgds-render.patch.py /tmp/frontend
    python3 /project-scripts/menu/patch-frontend.py /tmp/frontend
    patch -d /tmp/frontend -p1 < /project-scripts/menu/core-menu-marquee.patch
    cc -std=gnu99 -D_GNU_SOURCE -O2 -DPLUMOS_ENABLE_FBDEV_RENDERER=1 \
        -DPLUMOS_FBDEV_ENABLE_DRM=1 -DPLUMOS_FBDEV_ENABLE_PNG=1 -DPLUMOS_FBDEV_ENABLE_FREETYPE=1 \
        $(pkg-config --cflags libpng freetype2 libdrm) /tmp/frontend/plumos_controller_ui.c \
        $(pkg-config --libs libpng freetype2 libdrm) -lm -o "$image/bin/plumos-controller-ui-rgds"
    python3 /project-scripts/menu/patch-hardware-keys.py \
        /reference/services/plumos_bubble_volume_keys.c /tmp/hardware-keys.c
    cc -O2 -Wall -Wextra -Werror /tmp/hardware-keys.c \
        -o "$image/bin/plumos-volume-keys"
    cc -O2 -Wall -Wextra -Werror $(pkg-config --cflags freetype2 libdrm) \
        /project-scripts/menu/control-panel.c $(pkg-config --libs freetype2 libdrm) \
        -o "$image/bin/plumos-control-panel"
    install -m 755 /project-scripts/menu/frontend-launch "$image/bin/plumos-controller-ui"
    python3 /project-scripts/retroarch/refresh-melonds-launch.py "$image/bin/plumos-retroarch-launch"
    bash /project-scripts/menu/ftp/build.sh /ftp/busybox-1.36.1.tar.bz2 "$image/share/rgds-network"
    install -m 755 /project-scripts/menu/runtime/plumos-volume-control \
        /project-scripts/menu/runtime/plumos-display-control \
        /project-scripts/menu/runtime/plumos-system-setting-write \
        /project-scripts/menu/runtime/plumos-network-services \
        /project-scripts/menu/runtime/plumos-sftp-server "$image/bin/"
    install -m 755 /project-scripts/menu/runtime/plumos-system-update "$image/bin/"
    python3 /project-scripts/menu/patch-update-help.py "$image"
    install -m 644 /release-version "$image/VERSION"
    sh -n "$image/bin/plumos-pocket-native-launch"
    sh -n "$image/bin/plumos-standalone-launch"
    sh -n "$image/bin/plumos-yabasanshiro-pirry-launch"
    (
        cd "$image"
        profile=emulator/standalone/pocket-native
        sha256sum VERSION config/frontend/systems.json themes/default/logos/systems/3ds.png bin/plumos-standalone-launch \
            bin/plumos-yabasanshiro-pirry-launch \
            emulator/standalone/yabasanshiro-pirry/yabasanshiro-pirry \
            bin/plumos-controller-ui bin/plumos-controller-ui-rgds bin/plumos-volume-keys bin/plumos-volume-control \
            bin/plumos-display-control bin/plumos-system-setting-write bin/plumos-control-panel bin/plumos-retroarch-launch \
            bin/plumos-network-services bin/plumos-sftp-server \
            bin/plumos-system-update share/frontend/lang/*.lang \
            bin/plumos-pocket-native-launch "$profile/pocket-native" "$profile/rom-fingerprints" \
            "$profile/gles/libmali.so.1" "$profile/gles/END_USER_LICENCE_AGREEMENT.txt" \
            "$profile/settings.toml" "$profile/games/0004000000030600/settings.toml" \
            "$profile/games/0004000000030600/title.so"
    ) > /package/installed-files.sha256
    archive=/package/$package.squashfs
    mksquashfs "$image" "$archive.next" -noappend -all-root -no-xattrs \
        -no-progress -comp xz -b 524288 -processors 6
    mv -f "$archive.next" "$archive"
    checksum=$(sha256sum "$archive")
    printf "%s rgds-plumos-v1\n" "${checksum%% *}" >"/package/$package.sha256"
    openssl pkeyutl -sign -inkey /signing/ed25519.pem -rawin -in "/package/$package.sha256" \
        -out "/package/$package.sig.next"
    openssl pkeyutl -verify -pubin -inkey "$installed_key" -rawin \
        -in "/package/$package.sha256" -sigfile "/package/$package.sig.next"
    mv -f "/package/$package.sig.next" "/package/$package.sig"
'
