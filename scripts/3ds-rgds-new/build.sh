#!/bin/bash
set -euo pipefail
project=$(cd "$(dirname "$0")/../.." && pwd)
experiment="$project/output/rgds-3ds-independent"
mkdir -p "$experiment"

"${RGDS_BUILD_DOCKER:-docker}" run --rm --network none -v plumos-rgds-azahar-work:/out \
  -v "$project/scripts/3ds:/scripts:ro" -v "$project/scripts/3ds-rgds-new:/new:ro" \
  -v "$experiment:/experiment" -e RGDS_BUILD_PICA_CACHE="${RGDS_BUILD_PICA_CACHE:-0}" \
  -e RGDS_BUILD_RENDERER="${RGDS_BUILD_RENDERER:-1}" \
  -e RGDS_BUILD_VISIBILITY="${RGDS_BUILD_VISIBILITY:-0}" \
  -e RGDS_BUILD_STENCIL="${RGDS_BUILD_STENCIL:-0}" \
  -e RGDS_BUILD_MONO="${RGDS_BUILD_MONO:-0}" \
  -e RGDS_BUILD_HANDHELD="${RGDS_BUILD_HANDHELD:-0}" \
  -e RGDS_BUILD_FPS_PROBE="${RGDS_BUILD_FPS_PROBE:-0}" \
  -e RGDS_BUILD_CPU_TIMING="${RGDS_BUILD_CPU_TIMING:-0}" \
  -e RGDS_BUILD_CPU_REGION="${RGDS_BUILD_CPU_REGION:-0}" \
  -e RGDS_BUILD_CPU_REGION_STACK="${RGDS_BUILD_CPU_REGION_STACK:-0}" \
  -e RGDS_BUILD_CPU_REGION_TEST="${RGDS_BUILD_CPU_REGION_TEST:-0}" \
  -e RGDS_BUILD_CPU_NATIVE_CACHE="${RGDS_BUILD_CPU_NATIVE_CACHE:-0}" \
  -e RGDS_BUILD_CPU_NATIVE_TEST="${RGDS_BUILD_CPU_NATIVE_TEST:-0}" \
  -e RGDS_BUILD_CPU_NATIVE_TIMING="${RGDS_BUILD_CPU_NATIVE_TIMING:-0}" \
  -e RGDS_BUILD_CPU_CACHED_GUEST="${RGDS_BUILD_CPU_CACHED_GUEST:-0}" \
  -e RGDS_BUILD_PICA_WORKER="${RGDS_BUILD_PICA_WORKER:-0}" \
  -e RGDS_BUILD_PICA_WORKER_PREP="${RGDS_BUILD_PICA_WORKER_PREP:-0}" \
  -e RGDS_BUILD_PRODUCER="${RGDS_BUILD_PRODUCER:-0}" \
  -e RGDS_BUILD_ARM11_PREP="${RGDS_BUILD_ARM11_PREP:-0}" \
  -e RGDS_BUILD_ARM11_OPT="${RGDS_BUILD_ARM11_OPT:-0}" \
  -e RGDS_BUILD_ARM11_NEW="${RGDS_BUILD_ARM11_NEW:-0}" \
  -e RGDS_BUILD_JOBS="${RGDS_BUILD_JOBS:-6}" -e PYTHONDONTWRITEBYTECODE=1 \
  -e RGDS_BUILD_OUTPUT="${RGDS_BUILD_OUTPUT:-plumos-3ds}" \
  plumos-rgds-azahar:bookworm bash -euc '
    source /scripts/bookworm-compat.sh
    cd /out/source/src
    files=(
      video_core/gpu.cpp
      video_core/pica/pica_core.cpp
      video_core/pica/pica_core.h
      video_core/renderer_vulkan/vk_texture_runtime.h
      video_core/renderer_vulkan/vk_render_manager.h
      video_core/renderer_vulkan/vk_render_manager.cpp
      video_core/renderer_vulkan/vk_rasterizer.cpp
      video_core/renderer_vulkan/renderer_vulkan.cpp
      video_core/renderer_vulkan/rgds_fps_overlay.inl
      audio_core/dsp_interface.cpp
    )
    if [ "$RGDS_BUILD_VISIBILITY" = 1 ]; then
      files+=(
        audio_core/csnd.cpp
        audio_core/hle/source.cpp
        core/arm/dynarmic/arm_dynarmic.cpp
        core/arm/dyncom/arm_dyncom.cpp
        core/arm/fastinterp/fastinterp.cpp
        core/memory.cpp
        video_core/rasterizer_accelerated.cpp
        video_core/rasterizer_cache/rasterizer_cache.h
        video_core/renderer_vulkan/vk_rasterizer.h
      )
    fi
    if [ "$RGDS_BUILD_STENCIL" = 1 ]; then
      [ "$RGDS_BUILD_VISIBILITY" = 1 ]
      files+=(video_core/shader/generator/spv_fs_shader_gen.cpp)
    fi
    if [ "$RGDS_BUILD_MONO" = 1 ]; then
      [ "$RGDS_BUILD_RENDERER" = 1 ]
      files+=(citra_rgds.cpp core/hle/service/cfg/cfg.cpp core/hle/service/hid/hid.cpp
              core/hle/kernel/shared_page.cpp)
    fi
    if [ "$RGDS_BUILD_HANDHELD" = 1 ]; then
      files+=(video_core/renderer_vulkan/vk_shader_disk_cache.h)
    fi
    if [ "$RGDS_BUILD_STENCIL" = 1 ] || [ "$RGDS_BUILD_HANDHELD" = 1 ]; then
      files+=(video_core/renderer_vulkan/vk_shader_disk_cache.cpp)
    fi
    if [ "$RGDS_BUILD_FPS_PROBE" = 1 ]; then
      [ "$RGDS_BUILD_RENDERER" = 1 ]
      files+=(citra_rgds.cpp core/core.cpp video_core/renderer_base.cpp
              video_core/renderer_vulkan/vk_scheduler.cpp
              video_core/renderer_vulkan/vk_present_window.cpp)
    fi
    if [ "$RGDS_BUILD_CPU_TIMING" = 1 ]; then
      [ "$RGDS_BUILD_FPS_PROBE" = 1 ]
      files+=(core/arm/dynarmic/arm_dynarmic.cpp)
    fi
    files=("${files[@]/#/src/}")
    cd /out/source
    if [ "$RGDS_BUILD_CPU_TIMING" = 1 ]; then
      files+=(externals/dynarmic/src/dynarmic/backend/arm64/address_space.cpp)
    fi
    generated_files=()
    if [ "$RGDS_BUILD_CPU_REGION" = 1 ]; then
      modified=$(python3 /new/cpu-region.py --files)
      generated=$(python3 /new/cpu-region.py --created && python3 /new/cpu-region-profile.py --created)
      mapfile -t region_files <<< "$modified"
      mapfile -t generated_files <<< "$generated"
      files+=("${region_files[@]}")
    fi
    if [ "$RGDS_BUILD_CPU_REGION_STACK" = 1 ]; then
      [ "$RGDS_BUILD_CPU_REGION" = 1 ]
      generated_files+=("$(python3 /new/cpu-region-stack.py --created)")
    fi
    optional_overlays=(/new/low-quality.py)
    if [ "$RGDS_BUILD_CPU_NATIVE_CACHE" = 1 ]; then
      optional_overlays+=(/new/cpu-native-cache.py)
    fi
    if [ "$RGDS_BUILD_CPU_CACHED_GUEST" = 1 ]; then
      [ "$RGDS_BUILD_CPU_NATIVE_CACHE" = 1 ]
      optional_overlays+=(/new/cpu-cached-guest.py)
    fi
    if [ "$RGDS_BUILD_PRODUCER" = 1 ]; then
      [ "$RGDS_BUILD_FPS_PROBE" = 1 ]
      optional_overlays+=(/new/producer-lists.py /new/producer-map.py /new/producer-writes.py)
    fi
    if [ "$RGDS_BUILD_ARM11_PREP" = 1 ]; then
      [ "$RGDS_BUILD_PRODUCER" = 1 ]
      optional_overlays+=(/new/prep-pica.py)
    fi
    if [ "$RGDS_BUILD_ARM11_OPT" = 1 ]; then
      optional_overlays+=(/new/arm11-flag-test.py /new/arm11-reselect.py /new/arm11-register-pair.py)
    fi
    if [ "$RGDS_BUILD_ARM11_NEW" = 1 ]; then
      optional_overlays+=(/new/arm11-new/integrate.py /new/arm11-new/legacy-budget.py
                          /new/arm11-new/exclusive-bridge.py)
    fi
    if [ "$RGDS_BUILD_CPU_NATIVE_TIMING" = 1 ]; then
      [ "$RGDS_BUILD_CPU_NATIVE_CACHE" = 1 ] && [ "$RGDS_BUILD_CPU_TIMING" = 1 ]
    fi
    if [ "$RGDS_BUILD_PICA_WORKER" = 1 ]; then
      optional_overlays+=(/new/pica-worker.py)
    fi
    if [ "$RGDS_BUILD_PICA_WORKER_PREP" = 1 ]; then
      [ "$RGDS_BUILD_PICA_WORKER" = 1 ]
      optional_overlays+=(/new/pica-worker-prep.py)
    fi
    for overlay in "${optional_overlays[@]}"; do
      modified=$(python3 "$overlay" --files)
      generated=$(python3 "$overlay" --created)
      mapfile -t overlay_files <<< "$modified"
      files+=("${overlay_files[@]}")
      if [ -n "$generated" ]; then
        mapfile -t overlay_generated <<< "$generated"
        generated_files+=("${overlay_generated[@]}")
      fi
    done
    if [ "$RGDS_BUILD_CPU_REGION_TEST" = 1 ] || [ "$RGDS_BUILD_CPU_NATIVE_TEST" = 1 ]; then
      files+=(src/CMakeLists.txt)
    fi
    mapfile -t files < <(printf "%s\n" "${files[@]}" | LC_ALL=C sort -u)
    backup=$(mktemp -d)
    cp -p --parents "${files[@]}" "$backup"
    restore() {
      cd /out/source
      for file in "${files[@]}"; do
        if ! cmp -s "$backup/$file" "$file"; then cp "$backup/$file" "$file"; fi
      done
      if [ "${#generated_files[@]}" -gt 0 ]; then rm -f -- "${generated_files[@]}"; fi
      cd src
      rm -f video_core/rgds_frame_scheduler.h video_core/pica/rgds_command_cache.h
      rm -f video_core/rgds_visibility.h video_core/rgds_visibility_ranges.h core/rgds_visibility_cpu.h
      rm -f video_core/rgds_mono_display.h core/hle/rgds_mono_capability.h
      rm -f video_core/rgds_handheld_render.h
      rm -f video_core/rgds_fps_probe.h common/rgds_fps_probe_timing.h
      rm -rf "$backup"
    }
    trap restore EXIT
    cd /out/source/src
    overlay_flags=()
    if [ "$RGDS_BUILD_RENDERER" = 0 ]; then overlay_flags=(--telemetry-only); fi
    python3 /new/vulkan-overlay.py "$PWD" "${overlay_flags[@]}"
    if [ "$RGDS_BUILD_PICA_CACHE" = 1 ]; then
      python3 /new/pica-cache.patch.py /out/source
    fi
    if [ "$RGDS_BUILD_VISIBILITY" = 1 ]; then
      python3 /new/visibility-core.py "$PWD"
      python3 /new/visibility-cpu.py "$PWD"
      python3 /new/visibility-gpu.py /out/source
    fi
    if [ "$RGDS_BUILD_STENCIL" = 1 ]; then
      python3 /new/stencil-overlay.py "$PWD"
    fi
    if [ "$RGDS_BUILD_MONO" = 1 ]; then
      python3 /new/mono-capability.py "$PWD"
      python3 /new/mono-display.py "$PWD"
    fi
    if [ "$RGDS_BUILD_HANDHELD" = 1 ]; then
      python3 /new/handheld-render.py "$PWD"
    fi
    if [ "$RGDS_BUILD_FPS_PROBE" = 1 ]; then
      python3 /new/fps-probe-display.py "$PWD"
      python3 /new/fps-probe-draw.py "$PWD"
      timing_flags=()
      if [ "$RGDS_BUILD_CPU_TIMING" = 1 ]; then timing_flags=(--cpu); fi
      python3 /new/fps-probe-timing.py "$PWD" "${timing_flags[@]}"
    fi
    if [ "$RGDS_BUILD_CPU_REGION" = 1 ]; then
      python3 /new/cpu-region.py /out/source
      if [ "$RGDS_BUILD_CPU_REGION_STACK" = 1 ]; then
        python3 /new/cpu-region-stack.py /out/source
      fi
      python3 /new/cpu-region-profile.py /out/source
      python3 /new/cpu-region-poll.py /out/source
    fi
    for overlay in "${optional_overlays[@]}"; do
      python3 "$overlay" /out/source
    done
    if [ "$RGDS_BUILD_CPU_NATIVE_TIMING" = 1 ]; then
      python3 /new/cpu-native-timing.py /out/source
    fi
    targets=(azahar-rgds)
    if [ "$RGDS_BUILD_CPU_NATIVE_TEST" = 1 ]; then
      [ "$RGDS_BUILD_CPU_NATIVE_CACHE" = 1 ]
      cat >>CMakeLists.txt <<"CMAKE"

add_executable(rgds-cpu-native-test /new/cpu-region-test.cpp)
target_link_libraries(rgds-cpu-native-test PRIVATE dynarmic)
target_compile_definitions(rgds-cpu-native-test PRIVATE RGDS_CPU_NATIVE_CACHE_FIXTURE=1)
set_target_properties(rgds-cpu-native-test PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "/out/build-native/region-test-bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "/out/build-native/region-test-bin")
CMAKE
      targets=(rgds-cpu-native-test "${targets[@]}")
    fi
    if [ "$RGDS_BUILD_CPU_REGION_TEST" = 1 ]; then
      [ "$RGDS_BUILD_CPU_REGION" = 1 ]
      cat >>CMakeLists.txt <<"CMAKE"

add_executable(rgds-cpu-region-test /new/cpu-region-test.cpp)
target_link_libraries(rgds-cpu-region-test PRIVATE dynarmic)
set_target_properties(rgds-cpu-region-test PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "/out/build-native/region-test-bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "/out/build-native/region-test-bin")
CMAKE
      targets=(rgds-cpu-region-test "${targets[@]}")
      if [ "$RGDS_BUILD_CPU_REGION_STACK" = 1 ]; then
        cat >>CMakeLists.txt <<"CMAKE"

add_executable(rgds-cpu-region-stack-test /new/cpu-region-stack-test.cpp)
target_link_libraries(rgds-cpu-region-stack-test PRIVATE dynarmic)
set_target_properties(rgds-cpu-region-stack-test PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "/out/build-native/region-test-bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "/out/build-native/region-test-bin")
CMAKE
        targets=(rgds-cpu-region-stack-test "${targets[@]}")
      fi
    fi
    # Other RGDS experiments restored temporary scheduler overlays with their
    # original timestamps. Rebuild all users of the restored class layout.
    touch video_core/renderer_vulkan/vk_scheduler.h video_core/renderer_vulkan/vk_scheduler.cpp
    cmake --build /out/build-native --target "${targets[@]}" --parallel "$RGDS_BUILD_JOBS"
    if [ "$RGDS_BUILD_CPU_NATIVE_TEST" = 1 ]; then
      bash /new/cpu-native-test.sh /out/build-native/region-test-bin/rgds-cpu-native-test \
        /experiment/native-cache-tests
    fi
    if [ "$RGDS_BUILD_CPU_REGION_TEST" = 1 ]; then
      test=/out/build-native/region-test-bin/rgds-cpu-region-test
      RGDS_CPU_REGION=0 "$test" >/experiment/cpu-region-test-control.log
      RGDS_CPU_REGION=1 RGDS_CPU_REGION_STATS=1 "$test" >/experiment/cpu-region-test-active.log \
        2>/experiment/cpu-region-test-counters.log
      diff -u /experiment/cpu-region-test-control.log /experiment/cpu-region-test-active.log
      grep -Eq "executed=[1-9][0-9]*" /experiment/cpu-region-test-counters.log
      RGDS_CPU_REGION=0 RGDS_CPU_REGION_STATS=1 RGDS_CPU_POLL_STATS=1 "$test" \
        >/experiment/cpu-region-poll-test.log 2>/experiment/cpu-region-poll-counters.log
      diff -u /experiment/cpu-region-test-control.log /experiment/cpu-region-poll-test.log
      grep -Eq "poll_iterations=[1-9][0-9]*" /experiment/cpu-region-poll-counters.log
      profile=$(mktemp -d)
      RGDS_CPU_REGION=1 RGDS_CPU_REGION_PROFILE=record RGDS_CPU_REGION_PROFILE_PATH="$profile/regions" \
        "$test" >"$profile/record.log" 2>/experiment/cpu-region-profile-record.log
      RGDS_CPU_REGION=1 RGDS_CPU_REGION_PROFILE=use RGDS_CPU_REGION_PROFILE_PATH="$profile/regions" \
        "$test" >"$profile/reuse.log" 2>/experiment/cpu-region-profile-reuse.log
      diff -u /experiment/cpu-region-test-control.log "$profile/record.log"
      diff -u /experiment/cpu-region-test-control.log "$profile/reuse.log"
      grep -Eq "written=[1-9][0-9]*" /experiment/cpu-region-profile-record.log
      grep -Eq "matched=[1-9][0-9]*" /experiment/cpu-region-profile-reuse.log
      grep -Eq "invalid=[1-9][0-9]*" /experiment/cpu-region-profile-reuse.log
      rm -rf "$profile"
      if [ "$RGDS_BUILD_CPU_REGION_STACK" = 1 ]; then
        stack_test=/out/build-native/region-test-bin/rgds-cpu-region-stack-test
        RGDS_CPU_REGION=0 "$stack_test" >/experiment/cpu-region-stack-test-control.log
        RGDS_CPU_REGION=1 RGDS_CPU_REGION_STACK=1 RGDS_CPU_REGION_STATS=1 "$stack_test" \
          >/experiment/cpu-region-stack-test-active.log 2>/experiment/cpu-region-stack-counters.log
        diff -u /experiment/cpu-region-stack-test-control.log /experiment/cpu-region-stack-test-active.log
        grep -Eq "executed=[1-9][0-9]*" /experiment/cpu-region-stack-counters.log
      fi
    fi
    [[ $RGDS_BUILD_OUTPUT =~ ^[A-Za-z0-9_-]+$ ]]
    result=/experiment/$RGDS_BUILD_OUTPUT
    strip --strip-unneeded -o "$result.next" /out/build-native/bin/Release/azahar-rgds
    mv -f "$result.next" "$result"
    if [ "$RGDS_BUILD_OUTPUT" = plumos-3ds ]; then ln -sf plumos-3ds /experiment/azahar-rgds; fi
   '
