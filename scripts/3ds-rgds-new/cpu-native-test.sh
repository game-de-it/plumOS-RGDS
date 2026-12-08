#!/bin/bash
set -euo pipefail

runner=$1
reports=$2
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
mkdir -p "$reports"
umask 077

run() {
    local mode=$1 path=$2 name=$3
    RGDS_CPU_NATIVE_CACHE="$mode" RGDS_CPU_NATIVE_CACHE_PATH="$path" \
        RGDS_CPU_NATIVE_CACHE_FAST="${5:-0}" \
        "$runner" "${4:---native-cache}" >"$reports/$name.log" 2>"$reports/$name-cache.log"
}

cache=$temp/native-cache
run off "$cache" control
run record "$cache" record
test -s "$cache"
run use "$cache" restored
cmp "$reports/control.log" "$reports/record.log"
cmp "$reports/control.log" "$reports/restored.log"
grep -Eq 'RGDS CPU NATIVE CACHE mode=record written=[1-9][0-9]*' "$reports/record-cache.log"
grep -Eq 'RGDS CPU NATIVE CACHE mode=use .*hits=[1-9][0-9]*' "$reports/restored-cache.log"
run use "$cache" fast-restored --native-cache 1
cmp "$reports/control.log" "$reports/fast-restored.log"
grep -Eq 'RGDS CPU NATIVE CACHE mode=use .*hits=[1-9][0-9]*' "$reports/fast-restored-cache.log"
run off "$cache" changed-control --native-cache-mutation
run use "$cache" changed-callee --native-cache-mutation
cmp "$reports/changed-control.log" "$reports/changed-callee.log"
grep -Eq 'RGDS CPU NATIVE CACHE mode=use .*invalid=[1-9][0-9]*' "$reports/changed-callee-cache.log"
run use "$cache" fast-changed-callee --native-cache-mutation 1
cmp "$reports/changed-control.log" "$reports/fast-changed-callee.log"
grep -Eq 'RGDS CPU NATIVE CACHE mode=use .*invalid=[1-9][0-9]*' "$reports/fast-changed-callee-cache.log"

# Untrusted permissions and interrupted writes exercise the ordinary JIT path.
cp "$cache" "$temp/unsafe"
chmod 0666 "$temp/unsafe"
run use "$temp/unsafe" unsafe-permissions
cmp "$reports/control.log" "$reports/unsafe-permissions.log"
head -c 32 "$cache" >"$temp/truncated"
run use "$temp/truncated" truncated
cmp "$reports/control.log" "$reports/truncated.log"
python3 - "$cache" "$temp/bit-flip" <<'PY'
from pathlib import Path
import sys

original = bytearray(Path(sys.argv[1]).read_bytes())
original[len(original) // 2] ^= 0x01
Path(sys.argv[2]).write_bytes(original)
PY
run use "$temp/bit-flip" bit-flip
cmp "$reports/control.log" "$reports/bit-flip.log"
for name in unsafe-permissions truncated bit-flip; do
    if grep -Eq 'RGDS CPU NATIVE CACHE mode=use .*hits=[1-9][0-9]*' "$reports/$name-cache.log"; then
        printf 'Unexpected native-code reuse for %s\n' "$name" >&2
        exit 1
    fi
done

wc -c <"$cache" >"$reports/cache-size.txt"
sha256sum "$cache" | cut -d ' ' -f 1 >"$reports/cache-sha256.txt"
