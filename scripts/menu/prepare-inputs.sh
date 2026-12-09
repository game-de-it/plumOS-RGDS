#!/bin/bash
set -euo pipefail
project=$1
stock=$2
output=$project/output
network=$output/inputs/rgds-menu-network
signing=$output/rgds-update-signing
mkdir -p "$network"
install -d -m700 "$signing"
bash "$project/scripts/menu/ftp/fetch.sh" "$output/inputs/rgds-ftp"
docker build --platform linux/arm64 -f "$project/scripts/menu/network.Dockerfile" \
    -t plumos-rgds-network:bookworm "$project/scripts/menu"
docker run --rm --platform linux/arm64 --network none \
    -v "$project/scripts/menu:/scripts:ro" -v "$stock:/stock.img.gz:ro" \
    -v "$output/inputs/rgds-ftp:/ftp:ro" \
    -v "$network:/network" -v "$signing:/signing" plumos-rgds-network:bookworm bash -euc '
    bash /scripts/stage-network.sh /network
    bash /scripts/ftp/build.sh /ftp/busybox-1.36.1.tar.bz2 /network
    python3 /scripts/extract-wifi.py /stock.img.gz /network/RTL8821CS.ko
    umask 077
    if [ ! -s /signing/ed25519.pem ]; then
        openssl genpkey -algorithm ED25519 -out /signing/ed25519.pem
    fi
    openssl pkey -in /signing/ed25519.pem -pubout -out /network/update-ed25519.pem
    chmod 644 /network/update-ed25519.pem
'
