#!/usr/bin/env bash
set -euo pipefail

scripts=$(cd -- "$(dirname -- "$0")" && pwd)
if (( $# < 1 )); then
    printf 'Usage: %s output-directory [--sample slug ROM profile]\n' "$0" >&2
    exit 2
fi
destination=$1
shift
python3 "$scripts/cpu-armhf-fixtures.py" "$destination" "$@"
destination=$(cd -- "$destination" && pwd)
docker run --rm --network none --platform linux/arm64 \
    -v "$scripts:/src:ro" -v "$destination:/results" \
    plumos-rk3566-drastic-tools:bookworm sh -euc '
    cd /results
    flags="-static -O3 -Wall -Wextra -Werror -I."
    arm-linux-gnueabihf-gcc $flags -march=armv7-a -mfpu=vfpv3-d16 -marm \
        /src/cpu-armhf-bench.c cpu-armhf-a32.S -o cpu-armhf-a32
    gcc $flags -march=armv8-a /src/cpu-armhf-bench.c cpu-armhf-a64.S -o cpu-armhf-a64
    ./cpu-armhf-a32 --build-check > host-a32-checks.csv
    ./cpu-armhf-a64 --build-check > host-a64-checks.csv
    cmp host-a32-checks.csv host-a64-checks.csv
    cat host-a64-checks.csv
    '
