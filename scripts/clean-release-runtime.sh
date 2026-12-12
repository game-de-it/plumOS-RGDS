#!/bin/bash
set -euo pipefail

# Run against the unpacked copy prepared for a public release.
runtime=${1:?Pass the unpacked RG DS release staging directory}
project=$(cd "$(dirname "$0")/.." && pwd)
test "$(cat "$runtime/RUNTIME_ABI")" = rgds-plumos-v1
pocket_native=$runtime/emulator/standalone/pocket-native
if [ -d "$pocket_native" ]; then
    # Keep the general-purpose runtime, its driver and the shared replacement font.
    # Test profiles include assets generated from developers' game dumps.
    test ! -L "$pocket_native"
    python3 "$project/scripts/3ds/replace-pocket-logo.py" "$pocket_native/pocket-native"
    install -Dm644 "$project/docs/licenses/pocket-native-0.6.6.txt" "$runtime/licenses/pocket-native-LICENSE"
    rm -rf -- "$pocket_native/games" "$pocket_native/rom-fingerprints"
    test -z "$(find "$pocket_native" -name title.so -o -name vertex.txt -o -name shaders.txt)"
    install -m755 "$project/scripts/3ds/plumos-pocket-native-launch" "$runtime/bin/plumos-pocket-native-launch"
fi

# The measured Azahar profile contains translated code and guest instructions
# recorded from a developer ROM. The general Azahar launcher works without it.
rm -rf -- "$runtime/emulator/standalone/azahar/aarch64"

reject_diagnostics() {
    [ -f "$1" ] || return 0
    if LC_ALL=C strings "$1" | grep -E "$2" >/dev/null; then
        printf 'Release runtime contains development instrumentation in %s\n' "$1" >&2
        exit 1
    fi
}
reject_diagnostics "$runtime/bin/retroarch-rgds" '^PLUMOS_RGDS_DS_TOUCH_TRACE$'
reject_diagnostics "$runtime/emulator/standalone/azahar/azahar-rgds" \
    '^PLUMOS_(RGDS_(JIT_TRACE|FPS_PROBE.*|CPU_TIMING|CPU_NATIVE_TIMING)|AZAHAR_AUDIO_STATS)$'
reject_diagnostics "$pocket_native/pocket-native" 'POCKET_NATIVE_(STATS|NAVIGATION_SKIP)|RGDS POCKET (GAME|AUDIO|NAVIGATION_SKIP)'
