if [ "$core_id" = melonds ] && [ -x "$PLUMOS_ROOT/bin/retroarch-rgds" ]; then
    retroarch=$PLUMOS_ROOT/bin/retroarch-rgds
    export PLUMOS_RGDS_DS_PANELS=1
    if [ -x "$PLUMOS_ROOT/bin/plumos-control-panel" ]; then
        "$PLUMOS_ROOT/bin/plumos-control-panel" --prepare-melonds ||
            printf '%s\n' 'Could not release the lower LCD startup plane' >&2
    fi
    for touch_name in /sys/class/input/event*/device/name; do
        [ "$(cat "$touch_name" 2>/dev/null)" = gt9xx-0 ] || continue
        touch_node=${touch_name%/device/name}
        export PLUMOS_RGDS_DS_TOUCH=/dev/input/${touch_node##*/}
        break
    done
    melonds_options="$PLUMOS_ROOT/config/retroarch/config/melonDS/melonDS.opt"
    mkdir -p "${melonds_options%/*}"
    melonds_next=$(mktemp "${melonds_options%/*}/.rgds-options.XXXXXX")
    if [ -f "$melonds_options" ]; then
        sed '/^[[:space:]]*melonds_\(screen_layout\|screen_gap\|touch_mode\|opengl_renderer\|threaded_renderer\)[[:space:]]*=/d' \
            "$melonds_options" > "$melonds_next"
    fi
    cat >> "$melonds_next" <<'NDS'
melonds_screen_layout = "Top/Bottom"
melonds_screen_gap = "0"
melonds_touch_mode = "Touch"
melonds_opengl_renderer = "disabled"
melonds_threaded_renderer = "enabled"
NDS
    mv -f "$melonds_next" "$melonds_options"
    {
        printf '%s\n' 'game_specific_options = "false"' 'global_core_options = "true"'
        printf 'core_options_path = "%s"\n' "$melonds_options"
        printf '%s\n' 'video_driver = "drm"' 'video_context_driver = ""'
        # Keep PCM queued through slow DS frames.
        printf '%s\n' 'audio_latency = "192"' 'audio_rate_control_delta = "0.02"'
        # R2 normally swaps the virtual LCDs. Keep the touch LCD on the Goodix panel.
        printf '%s\n' 'input_player1_r2_btn = "nul"' 'input_player1_r2_axis = "nul"'
    } >> "$append_config"
fi
