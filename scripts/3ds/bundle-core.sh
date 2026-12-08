#!/bin/bash
set -euo pipefail
destination=$1
binary=$(find /out/build -type f -name azahar_libretro.so -print -quit)
test -s "$binary"
install -d "$destination/lib"
install -m755 "$binary" "$destination/azahar_libretro.so"
strip --strip-unneeded "$destination/azahar_libretro.so"
ldd -r "$binary" | awk '
    /not found|undefined symbol/ {print > "/dev/stderr"; missing=1}
    /=> \/[^ ]+/ {print $3}
    /^[[:space:]]*\// {print $1}
    END {exit missing}
' | while read -r dependency; do
    base=${dependency##*/}
    case "$base" in
        ld-linux-*.so.*|libc.so.*|libm.so.*|libdl.so.*|libpthread.so.*|librt.so.*|libgcc_s.so.*|libstdc++.so.*) ;;
        *) install -m644 "$dependency" "$destination/lib/$base" ;;
    esac
done
install -m644 /out/source/LICENSE.txt "$destination/LICENSE"
bash /scripts/build-kms.sh "$destination"
printf 'Azahar 2127.1\nhttps://github.com/azahar-emu/azahar\nb354888d38e94d3d0df487ffa8be5759b1741ff4\n' >"$destination/SOURCE"
