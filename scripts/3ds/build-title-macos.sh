#!/bin/bash
# Convert one decrypted cartridge dump locally with the v0.6.6 recompiler.
set -euo pipefail
if [[ $# != 1 || ! -f "$1" ]]; then
    echo 'Usage: bash build-title-macos.sh "/path/to/game.3ds"' >&2
    exit 2
fi
case "$1" in
    *.[cC][cC][iI]|*.3[dD][sS]) ;;
    *) echo 'Expected a decrypted .cci or .3ds file.' >&2; exit 2 ;;
esac
folder=$(cd "$(dirname "$1")" && pwd -P)
rom="$folder/${1##*/}"
out="$folder/title.so"
if [[ -e "$out" || -L "$out" ]]; then
    echo "Already exists: $out" >&2
    exit 1
fi
docker info >/dev/null
image=plumos-rgds-recomp:0.6.6
# No local files (in particular, no ROMs) enter the Docker build context.
docker build --platform linux/arm64 -t "$image" - <<'DOCKER'
FROM rust:1.95-slim-bookworm
RUN apt-get update && apt-get install -y --no-install-recommends git clang libc6-dev binutils && rm -rf /var/lib/apt/lists/*
RUN git clone -q --depth 1 --branch v0.6.6 https://github.com/whovian64/pocket-native.git /src && \
    cd /src && test "$(git rev-parse HEAD)" = 35d84e5def5a7955e0e36a43bf29044d93e38925 && \
    cargo build --locked --release -j 3 -p recomp3ds --bin 3dsrecomp
ENV RECOMP_TARGET=aarch64-linux-gnu RECOMP_A64=1 RECOMP_CFLAGS=-DRECOMP_FASTMEM CC=clang RECOMP_JOBS=3
RUN apt-get update && apt-get install -y --no-install-recommends lld && rm -rf /var/lib/apt/lists/*
WORKDIR /src
DOCKER

tmp=$(mktemp -d "$folder/.rgds-XXXXXX")
trap 'rm -f "$tmp/title.so"; rmdir "$tmp"' EXIT
docker run --rm --platform linux/arm64 --network none \
    -v "$rom:/game.3ds:ro" -v "$tmp:/result" "$image" bash -euc '
    mkdir /work
    target/release/3dsrecomp build /game.3ds /work
    strip -o /result/title.so /work/*.so
    readelf -h /result/title.so | grep "Machine:.*AArch64"
    readelf -h /result/title.so | grep "Type:.*DYN"
'
mv -n "$tmp/title.so" "$out"
echo "Created: $out"
