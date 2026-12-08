#!/bin/bash
set -euo pipefail
project=$1
stock=$2
output=$project/output
network=$output/inputs/rgds-menu-network
signing=$output/rgds-update-signing
mkdir -p "$network"
install -d -m700 "$signing"
docker build --platform linux/arm64 -f "$project/scripts/menu/network.Dockerfile" \
    -t plumos-rgds-network:bookworm "$project/scripts/menu"
docker run --rm --platform linux/arm64 --network none \
    -v "$project/scripts/menu:/scripts:ro" -v "$stock:/stock.img.gz:ro" \
    -v "$network:/network" -v "$signing:/signing" plumos-rgds-network:bookworm bash -euc '
    bash /scripts/stage-network.sh /network
    python3 /scripts/extract-wifi.py /stock.img.gz /network/RTL8821CS.ko
    umask 077
    if [ ! -s /signing/ed25519.pem ]; then
        openssl genpkey -algorithm ED25519 -out /signing/ed25519.pem
    fi
    openssl pkey -in /signing/ed25519.pem -pubout -out /network/update-ed25519.pem
    chmod 644 /network/update-ed25519.pem
'
