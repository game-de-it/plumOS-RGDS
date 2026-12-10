#!/bin/bash
set -euo pipefail

project=$(cd "$(dirname "$0")/.." && pwd)
reference=${1:-$project/../plumOS-RK3566}
stock=${2:-$HOME/Downloads/RGDS/rgds_sdcard_20261009.img.gz}
image=$reference/output/v0.2.2-release-work/plumOS-RK3566-v0.2.2.img
source=$reference/output/rgb30-v022/pinned-frontend-final/source/src/frontend
assets=$reference/output/splash-handoff/assets
pico=$reference/output/rg-arc-runtime/bubble/output/build/picoarch-bubble/plumOS-V90S/build/picoarch-v90s
retroarch=$reference/output/rg-arc-runtime/bubble/output/build/retroarch-bubble-v1.22.2
builder=plumos-rgds-builder:bookworm
output=$project/output

for input in "$stock" "$image" "$source/plumos_controller_ui.c" "$assets/boot-splash.xrgb" \
    "$retroarch/config.mk"; do
    test -s "$input"
done
mkdir -p "$output"
"$project/scripts/fetch-melonds.sh" "$output/inputs/melonds"
"$project/scripts/fetch-numero.sh" "$output/inputs/numero"
bash "$project/scripts/vmu/fetch.sh" "$output/inputs/vmu"
bash "$project/scripts/fetch-mame2010.sh" "$output/inputs/mame2010"
bash "$project/scripts/fetch-nds.sh" "$output/inputs/nds"
bash "$project/scripts/saturn/build-pirry-rgds.sh" "$reference" "$output/inputs/pirry-rgds"
docker build --platform linux/arm64 --tag "$builder" - < "$project/scripts/Dockerfile"
bash "$project/scripts/menu/prepare-inputs.sh" "$project" "$stock"
bash "$project/scripts/3ds/prepare-inputs.sh" "$project" "$retroarch"
ppsspp20=${PLUMOS_PPSSPP20_BUILD:-$output/inputs/ppsspp-2.0/runtime}
if [ -z "${PLUMOS_PPSSPP20_BUILD:-}" ] && [ ! -s "$ppsspp20/SHA256SUMS" ]; then
    "$reference/prototype/emulators/build-ppsspp-2.0.sh" "${ppsspp20%/runtime}"
fi
test -s "$ppsspp20/SHA256SUMS"
docker run --rm --network none --platform linux/arm64 \
    -v "$project:/project:ro" -v "$output:/out" \
    -v "$stock:/stock.img.gz:ro" -v "$image:/reference.img:ro" \
    -v "$pico:/reference-pico:ro" -v "$source:/reference-fe:ro" -v "$assets:/reference-assets:ro" \
    -v "$source/../services:/reference-services:ro" \
    -v "$retroarch:/reference-retroarch:ro" \
    -v "$ppsspp20:/ppsspp20:ro" \
    -v "$reference/prototype/boot-system/power.c:/power.c:ro" \
    "$builder" bash /project/scripts/build-in-container.sh
