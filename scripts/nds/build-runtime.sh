#!/bin/bash
set -euo pipefail

archives=$1
target=$2
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/superdrastic" "$work/dsperate"

engine_root=$target/emulator/standalone
drastic=$engine_root/drastic64
dsperate=$engine_root/dsperate
mkdir -p "$drastic/compat" "$dsperate" "$target/licenses"

tar -xf "$archives/drastic.tar.gz" -C "$work" drastic/drastic_aarch64
package=$work/drastic/drastic_aarch64
install -m755 "$package/drastic" "$drastic/drastic"
cp -a "$package/system" "$drastic/"
install -m644 "$package/game_database.xml" "$drastic/game_database.xml"
install -m644 "$package/LICENSE.txt" "$target/licenses/drastic64-LICENSE.txt"
install -m644 "$package/LICENSE.pdf" "$target/licenses/drastic64-LICENSE.pdf"
for library in librt.so.1 libdl.so.2 libpthread.so.0; do
    # Bookworm folds the implementations into libc. DraStic still names these SONAMEs.
    install -m644 "/usr/lib/aarch64-linux-gnu/$library" "$drastic/compat/$library"
done

tar -xf "$archives/superdrastic.tar.gz" --strip-components=1 -C "$work/superdrastic"
sed -i 's/clang --target=aarch64-linux-gnu --sysroot=\$SR/clang/' "$work/superdrastic/build.sh"
bash "$work/superdrastic/build.sh" /
install -m755 "$work/superdrastic/build/libsuperdrastic.so" "$drastic/"
install -m644 "$work/superdrastic/LICENSE" "$target/licenses/superdrastic-LICENSE"
install -m644 "$work/superdrastic/THIRD_PARTY.md" "$target/licenses/superdrastic-THIRD_PARTY.md"

tar -xf "$archives/dsperate.tar.gz" --strip-components=1 -C "$work/dsperate"
cmake -S "$work/dsperate" -B "$work/dsperate-build" -DCMAKE_BUILD_TYPE=Release \
    -DDSPERATE_TUNE=-mcpu=cortex-a55 -DDSPERATE_TESTS=OFF -DDSPERATE_HEADLESS=OFF \
    -DDSPERATE_NET=OFF -DDSPERATE_CHEEVOS=OFF -DDSPERATE_WAYLAND=OFF \
    -DDSPERATE_VULKAN=ON
cmake --build "$work/dsperate-build" --parallel 8
install -m755 "$work/dsperate-build/src/frontend/sdl/dsperate" "$dsperate/dsperate"
strip --strip-unneeded "$dsperate/dsperate"
install -m644 "$work/dsperate/LICENSE" "$target/licenses/dsperate-LICENSE"
