#!/usr/bin/env bash
set -euo pipefail

if (( $# < 2 || $# > 3 )); then
    printf 'Usage: %s output-directory ADB-serial [CPU-index]\n' "$0" >&2
    exit 2
fi
destination=$(cd -- "$1" && pwd)
serial=$2
cpu=${3:-3}
[[ $cpu =~ ^[0-9]+$ ]]
adb=("${ADB:-adb}" -s "$serial")
remote=$("${adb[@]}" shell -T 'mktemp -d /run/plumos-rgds/cpu-armhf.XXXXXX')
[[ $remote =~ ^/run/plumos-rgds/cpu-armhf\.[A-Za-z0-9]+$ ]]
cleanup() {
    "${adb[@]}" shell -T "rm -f '$remote/a32' '$remote/a64' && rmdir '$remote' && test ! -e '$remote'"
}
trap cleanup EXIT

for variant in a32 a64; do
    "${adb[@]}" push "$destination/cpu-armhf-$variant" "$remote/$variant"
done
"${adb[@]}" shell -T "chmod 700 '$remote/a32' '$remote/a64'"
{
    file "$destination/cpu-armhf-a32" "$destination/cpu-armhf-a64"
    "${adb[@]}" shell -T "uname -m; cat /sys/devices/system/cpu/cpu$cpu/cpufreq/scaling_governor; cat /sys/devices/system/cpu/cpu$cpu/cpufreq/scaling_cur_freq"
} > "$destination/adb-platform.txt"

n=0
for variant in a64 a32 a32 a64; do
    n=$((n + 1))
    stem="$destination/adb-$n-$variant"
    "${adb[@]}" shell -T "taskset -c $cpu '$remote/$variant' 1000000" \
        > "$stem.csv" 2> "$stem.seccomp"
    cmp <(cut -d, -f1-4 "$stem.csv") <(cut -d, -f1-4 "$destination/host-a64-checks.csv")
done
cleanup
trap - EXIT
printf 'Temporary device directory removed: %s\n' "$remote" > "$destination/adb-cleanup.txt"
