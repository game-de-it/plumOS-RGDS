#!/usr/bin/env bash
set -euo pipefail

source_dir=$(cd "$(dirname "$0")" && pwd)
destination=${1:?pass an output directory for the test executables}
mkdir -p "$destination"
compiler=${CXX:-c++}
flags=(-std=c++20 -O2 -Wall -Wextra -Werror -pedantic -frounding-math -ffp-contract=off)

"$compiler" "${flags[@]}" "$source_dir/interpreter.cpp" \
    "$source_dir/interpreter-test.cpp" -o "$destination/interpreter-test"
"$compiler" "${flags[@]}" "$source_dir/interpreter.cpp" "$source_dir/vfp.cpp" \
    "$source_dir/jit.cpp" "$source_dir/jit-test.cpp" -o "$destination/jit-test"
"$compiler" "${flags[@]}" "$source_dir/interpreter.cpp" "$source_dir/vfp.cpp" \
    "$source_dir/jit.cpp" "$source_dir/jit-vfp-test.cpp" -o "$destination/jit-vfp-test"
"$compiler" "${flags[@]}" "$source_dir/interpreter.cpp" "$source_dir/clock.cpp" \
    "$source_dir/vfp.cpp" "$source_dir/exceptions.cpp" "$source_dir/exclusive.cpp" "$source_dir/machine.cpp" \
    "$source_dir/clock-vfp-test.cpp" -o "$destination/clock-vfp-test"

"$destination/interpreter-test"
"$destination/jit-test"
"$destination/jit-vfp-test"
"$destination/clock-vfp-test"
