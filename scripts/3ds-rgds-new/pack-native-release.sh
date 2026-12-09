#!/bin/bash
set -euo pipefail

project=$(cd "$(dirname "$0")/../.." && pwd)
release="$project/output/rgds-3ds-native-release"
previous="$project/output/rgds-3ds-common30"
measured="$project/output/rgds-3ds-independent"
docker_bin=${RGDS_BUILD_DOCKER:-docker}
mkdir -p "$release"

"$docker_bin" run --rm --network none \
    -v "$release:/package" -v "$previous:/previous:ro" -v "$measured:/measured:ro" \
    -v "$project/scripts/3ds/plumos-azahar-launch:/launcher:ro" \
    -v "$project/VERSION:/release-version:ro" plumos-rgds-network:bookworm bash -euc '
    package=plumOS-RGDS-runtime
    cached_elf=/measured/plumos-3ds-native-pica
    cache_blob=/measured/native-cache-pica-zelda/record/zelda-native-cache.bin
    cached_sha=2ecd711e1287f3d80dfb0d6c8d51334c011bc6695339042d3c1e862c0eda1c55
    cache_sha=3648adb214da7be44d9a3e5d145f0c93989ed5d691286a97dba4a2f6ad2a7861
    printf "%s  %s\n" "$cached_sha" "$cached_elf" "$cache_sha" "$cache_blob" | sha256sum -c -
    previous_sha=$(cut -d" " -f1 "/previous/$package.sha256")
    printf "%s  %s\n" "$previous_sha" "/previous/$package.squashfs" | sha256sum -c -

    image=/tmp/runtime
    unsquashfs -no-progress -processors 4 -d "$image" "/previous/$package.squashfs"
    test "$(cat "$image/VERSION")" = 0.1.0-test35
    test "$(cat "$image/RUNTIME_ABI")" = rgds-plumos-v1
    bundle=emulator/standalone/azahar
    profile="$image/$bundle/aarch64"
    install -d -m 755 "$profile"
    install -d -m 700 "$profile/cache"
    install -m 755 "$cached_elf" "$profile/azahar-rgds"
    install -m 600 "$cache_blob" "$profile/cache/native-cache"
    printf "%s\n" "738209792 07ee3281059114cad9b1d2cf90d9197195987f218f6b9fd3b841f797a234b88d" \
        >"$profile/content-fingerprint"
    install -m 755 /launcher "$image/bin/plumos-azahar-launch"
    install -m 644 /release-version "$image/VERSION"
    python3 - "$image/config/frontend/systems.json" <<'"'"'PY'"'"'
import json
from pathlib import Path
import sys

path = Path(sys.argv[1])
catalog = json.loads(path.read_text())
system, = (item for item in catalog["systems"] if item["id"] == "3ds")
assert "standalone:azahar" in system["launch_profiles"]
system["default_launch_profile"] = "standalone:azahar"
path.write_text(json.dumps(catalog, ensure_ascii=False, indent=2) + "\n")
PY

    (cd "$image"
     sha256sum VERSION config/frontend/systems.json bin/plumos-azahar-launch "$bundle/azahar-rgds" \
         "$bundle/aarch64/azahar-rgds" "$bundle/aarch64/cache/native-cache" \
         "$bundle/aarch64/content-fingerprint") > /package/installed-files.sha256
    mksquashfs "$image" "/package/$package.squashfs.next" -noappend -all-root -no-xattrs \
        -no-progress -comp lzo -b 524288 -processors 6
    mv -f "/package/$package.squashfs.next" "/package/$package.squashfs"
    checksum=$(sha256sum "/package/$package.squashfs")
    printf "%s rgds-plumos-v1\n" "${checksum%% *}" >"/package/$package.sha256"
    unsquashfs -ll "/package/$package.squashfs" "$bundle/aarch64" > /package/seed-permissions.txt
    grep -q "^drwx------ root/root .*aarch64/cache$" /package/seed-permissions.txt
    grep -q "^-rw------- root/root .*aarch64/cache/native-cache$" /package/seed-permissions.txt
'

"$docker_bin" run --rm --network none -v "$release:/package" \
    -v "$project/output/rgds-update-signing:/signing:ro" plumos-rgds-network:bookworm sh -euc '
    package=/package/plumOS-RGDS-runtime
    unsquashfs -cat "$package.squashfs" share/rgds-network/update-ed25519.pem > /tmp/installed-update-key.pem
    openssl pkey -in /signing/ed25519.pem -pubout -out /tmp/runtime-public.pem
    cmp /tmp/installed-update-key.pem /tmp/runtime-public.pem
    openssl pkeyutl -sign -inkey /signing/ed25519.pem -rawin -in "$package.sha256" \
        -out "$package.sig.next"
    openssl pkeyutl -verify -pubin -inkey /tmp/installed-update-key.pem -rawin -in "$package.sha256" \
        -sigfile "$package.sig.next"
    mv -f "$package.sig.next" "$package.sig"
'
