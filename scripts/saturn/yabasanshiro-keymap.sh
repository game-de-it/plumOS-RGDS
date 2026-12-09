#!/bin/sh
set -eu

defaults=${2:?}
active=${3:?}

# The menu reads the SDL input profile separately from the game keymap.
menu_dir=${active%/*/*}/.emulationstation
if [ ! -e "$menu_dir/es_temporaryinput.cfg" ]; then
    mkdir -p "$menu_dir"
    cp "$defaults/rgds-input.xml" "$menu_dir/es_temporaryinput.cfg.next"
    mv -f "$menu_dir/es_temporaryinput.cfg.next" "$menu_dir/es_temporaryinput.cfg"
fi

# Only migrate the factory maps supplied by earlier RGDS runtimes.
if [ -s "$active" ] &&
   ! cmp -s "$defaults/keymapv2.json" "$active" &&
   ! cmp -s "$defaults/keymapv2-arc.json" "$active" &&
   ! sed -e '/"analog[xy]":/d' -e 's/\(    "start": .*}\),$/\1/' \
       "$defaults/keymapv2-rgds.json" | cmp -s - "$active" &&
   ! sed 's/190000004b4800000111000000010000/19009b4d4b4800000111000000010000/g' \
       "$defaults/keymapv2.json" | cmp -s - "$active"; then
    exit 0
fi
next=$(mktemp "$active.rgds.XXXXXX")
trap 'rm -f "$next"' EXIT
trap 'exit 1' HUP INT TERM
cat "$defaults/keymapv2-rgds.json" >"$next"
mv -f "$next" "$active"
