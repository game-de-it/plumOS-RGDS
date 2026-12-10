#!/bin/bash
set -euo pipefail

# Run against the unpacked copy prepared for a public release.
runtime=${1:?Pass the unpacked RG DS release staging directory}
test "$(cat "$runtime/RUNTIME_ABI")" = rgds-plumos-v1
pocket_native=$runtime/emulator/standalone/pocket-native
if [ -d "$pocket_native" ]; then
    # Keep the general-purpose runtime, its driver and the shared replacement font.
    # Test profiles include assets generated from developers' game dumps.
    test ! -L "$pocket_native"
    rm -rf -- "$pocket_native/games" "$pocket_native/rom-fingerprints"
    test -z "$(find "$pocket_native" -name title.so -o -name vertex.txt -o -name shaders.txt)"
fi

# The measured Azahar profile contains translated code and guest instructions
# recorded from a developer ROM. The general Azahar launcher works without it.
rm -rf -- "$runtime/emulator/standalone/azahar/aarch64"
