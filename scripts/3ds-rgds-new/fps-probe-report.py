#!/usr/bin/env python3
"""Compare the saved RGDS 5 FPS diagnostic captures without accessing the device.

Pass the directory containing the probe5-* runs. The report aligns cumulative
instrumentation counters to the guest-time endpoints in each game report and
keeps physical flips, guest swaps, and GPU queue submissions distinct.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
from pathlib import Path
import re


@dataclass(frozen=True)
class Mode:
    name: str
    lcd_cap: int
    diagnostic_draw_bypass: bool


MODES = (
    Mode("baseline", 30, False),
    Mode("lcd", 5, False),
    Mode("submit", 5, True),
    Mode("raster", 5, True),
    Mode("raster0", 5, True),
)
TITLES = ("kart", "zelda")
PROBE_TAG = "RGDS PROBE SAMPLE "
PROBE_FIELDS = (
    "host_present", "host_held", "raster_requested", "raster_skipped",
    "submit_requested", "submit_skipped", "allowed_guest_epochs",
)
TIMING_TAG = "RGDS FPS TIMING "
TIMING_STAGES = (
    "other_ns", "guest_ns", "pica_ns", "transfer_ns", "swap_ns", "vk_wait_ns",
    "vk_worker_ns", "present_frame_ns", "limiter_ns",
)
TIMING_FIELDS = ("thread_cpu_ns", "guest_ticks", "upper_updates", "lower_updates", *TIMING_STAGES)
ARM11_CLOCK_HZ = 268_111_856
FRAME_TAG = re.compile(r"(?m)^RGDS NEW FRAME (\d+) (\d+) (\d+) (\d+) (\d+) (\d+)$")
ARM_TAG = re.compile(r"(?m)^RGDS PROBE START (\w+) (\d+) (\d+)$")
VBLANK_TAG = re.compile(r"(?m)^RGDS PROBE SAMPLE (\d+) (\d+) ")
LIVE_START_TAG = re.compile(r"(\d+\.\d+): tracing_mark_write: LIVE_START")
FLIP_TAG = re.compile(r"(\d+\.\d+): drm_vblank_event_delivered: .*?\bcrtc=([01]),")
ANSI_CSI = re.compile(r"\x1b\[[0-?]*[ -/]*[@-~]")
ZELDA_FIRST_MOVE_US = 3_250_000


def rate(numerator, denominator, places=3):
    if numerator is None or not denominator:
        return None
    return round(numerator / denominator, places)


def difference(before, after):
    return round(after - before, 3) if before is not None and after is not None else None


def counter_window(log: str, tag: str, fields: tuple[str, ...], edges: dict, *,
                   named_clock: tuple[str, str] | None = None) -> dict:
    start, stop = edges["vblanks"]
    first, last = edges["monotonic_us"]
    window = {}
    previous = None
    for line_number, line in enumerate(log.splitlines(), 1):
        if not line.startswith(tag):
            continue
        tokens = line[len(tag):].split()
        if named_clock:
            names = (*named_clock, *fields)
            entries = {key: value for key, _, value in (token.partition("=") for token in tokens)}
            tokens = [entries.get(name, "") for name in names] if len(entries) == len(tokens) == len(names) else []
        if len(tokens) != len(fields) + 2 or not all(token.isdecimal() for token in tokens):
            return {"complete": False, "reason": f"Malformed {tag.strip()} at log line {line_number}."}
        row = tuple(map(int, tokens))
        vblank, stamp = row[:2]
        if not start <= vblank <= stop:
            continue
        if previous is not None and (vblank <= previous[0] or stamp <= previous[1] or
                                     any(old > new for old, new in zip(previous[2:], row[2:]))):
            return {"complete": False, "reason": f"Nonmonotonic {tag.strip()} counters in the sample window."}
        window[vblank] = row
        previous = row

    if start not in window or stop not in window:
        return {"complete": False, "reason": "Missing an exact guest VBlank counter endpoint.",
                "samples": len(window), "required_vblank_range": [start, stop]}
    a, b = window[start], window[stop]
    # Probe and benchmark telemetry can take separate clock samples at the same
    # guest VBlank. Keep that offset visible and always normalize by the benchmark.
    counts = {name: y - x for name, x, y in zip(fields, a[2:], b[2:])}
    ns_per_us = 1_000 if named_clock else 1
    return {"complete": True, "samples": len(window), "counts": counts,
            "counter_wall_elapsed_us": (b[1] - a[1]) / ns_per_us,
            "counter_endpoint_offsets_us": [a[1] / ns_per_us - first, b[1] / ns_per_us - last]}


def gate_stats(log: str, mode: Mode, edges: dict) -> dict:
    result = counter_window(log, PROBE_TAG, PROBE_FIELDS, edges)
    if not result["complete"]:
        return result
    counts = result["counts"]
    vblanks = edges["vblanks"][1] - edges["vblanks"][0]
    seconds = (edges["monotonic_us"][1] - edges["monotonic_us"][0]) / 1_000_000
    raster, raster_skipped = counts["raster_requested"], counts["raster_skipped"]
    submit, submit_skipped = counts["submit_requested"], counts["submit_skipped"]
    if raster_skipped > raster or submit_skipped > submit:
        return {"complete": False, "reason": "Omitted work exceeded requests in the counter window."}

    result.update(
        host_prepared_updates_hz=rate(counts["host_present"], seconds),
        host_held_updates_hz=rate(counts["host_held"], seconds),
        allowed_guest_epochs_percent=rate(100 * counts["allowed_guest_epochs"], vblanks),
        raster_requested_per_vblank=rate(raster, vblanks),
        raster_skipped_percent=rate(100 * raster_skipped, raster),
        vk_draw_requested_per_vblank=rate(submit, vblanks),
        vk_draw_executed_per_vblank=rate(submit - submit_skipped, vblanks),
        vk_draw_skipped_percent=rate(100 * submit_skipped, submit),
        prepared_updates_within_configured_cap=counts["host_present"] <= mode.lcd_cap * seconds + 1,
    )
    gates = {
        "baseline": raster_skipped == submit_skipped == 0,
        "lcd": raster_skipped == submit_skipped == 0,
        "submit": raster_skipped == 0 and 0 < submit_skipped < submit,
        "raster": 0 < raster_skipped < raster and submit_skipped == 0,
        "raster0": raster > 0 and raster_skipped == raster and submit_skipped == 0,
        "raster30": (0 < raster_skipped < raster and submit_skipped == 0 and
                     abs(2 * counts["allowed_guest_epochs"] - vblanks) <= 1),
    }
    result["matches_expected_draw_gate"] = gates[mode.name]
    return result


def timing_stats(log: str, edges: dict) -> dict | None:
    if TIMING_TAG not in log:
        return None
    result = counter_window(log, TIMING_TAG, TIMING_FIELDS, edges, named_clock=("vblanks", "wall_ns"))
    if not result["complete"]:
        return result
    counts = result["counts"]
    elapsed_ns = result["counter_wall_elapsed_us"] * 1_000
    vblanks = edges["vblanks"][1] - edges["vblanks"][0]
    result.update(
        guest_tick_speed_percent=rate(100 * counts["guest_ticks"] * 1_000_000_000,
                                      ARM11_CLOCK_HZ * elapsed_ns),
        emulator_thread_cpu_percent_of_wall=rate(100 * counts["thread_cpu_ns"], elapsed_ns),
        exclusive_wall_ms_per_vblank={key.removesuffix("_ns"): rate(counts[key], 1_000_000 * vblanks)
                                       for key in TIMING_STAGES},
        exclusive_wall_percent={key.removesuffix("_ns"): rate(100 * counts[key], elapsed_ns)
                                for key in TIMING_STAGES},
        exclusive_stage_sum_error_us=round((sum(counts[key] for key in TIMING_STAGES) - elapsed_ns) / 1_000, 3),
    )
    return result


def short_window(log: str, trace: str, mode: Mode, title: str, full_edges: dict,
                 normal_hz: float, vblanks: int) -> dict:
    start_arms = ARM_TAG.findall(log)
    if len(start_arms) != 1:
        return {"available": False, "reason": "Expected one probe arm marker."}
    arm_mode, arm_frame, arm_stamp = start_arms[0]
    arm_vblank, arm_us = int(arm_frame), int(arm_stamp)
    frame_rows = {row[1]: row for row in (tuple(map(int, match)) for match in FRAME_TAG.findall(log))}
    probes = {int(frame): int(stamp) for frame, stamp in VBLANK_TAG.findall(log)}
    live = LIVE_START_TAG.search(trace)
    live_start = round(float(live[1]) * 1_000_000) if live else None
    full_start, full_end = full_edges["vblanks"]
    # Exclude the potentially partial VBlank before the marker and retain exact
    # counters in both streams from the first common post-arm boundary.
    start = min((frame for frame, stamp in probes.items()
                 if max(arm_vblank, full_start) <= frame <= full_end and stamp >= arm_us
                 and frame in frame_rows), default=None)
    if start is None:
        return {"available": False, "reason": "No common counter sample after arming."}
    end = start + vblanks
    if end > full_end or end not in frame_rows or end not in probes:
        return {"available": False, "reason": "Missing exact short-window endpoint.",
                "required_vblank_range": [start, end]}
    left, right = frame_rows[start], frame_rows[end]
    first_us, last_us = left[0], right[0]
    if last_us <= first_us:
        return {"available": False, "reason": "Nonmonotonic short-window frame clock."}
    edges = {"vblanks": [start, end], "monotonic_us": [first_us, last_us]}
    seconds = (last_us - first_us) / 1_000_000
    flip_counts = {"upper": 0, "lower": 0}
    for stamp, crtc in FLIP_TAG.findall(trace):
        if first_us <= round(float(stamp) * 1_000_000) < last_us:
            flip_counts["upper" if crtc == "1" else "lower"] += 1
    if live_start is None:
        inside_first_input_hold = None
    elif title == "zelda":
        inside_first_input_hold = live_start <= first_us and last_us <= live_start + ZELDA_FIRST_MOVE_US
    else:
        inside_first_input_hold = first_us >= live_start
    return {
        "available": True,
        "reported_arm_mode": arm_mode,
        "arm_guest_vblank": arm_vblank,
        "start_vblanks_after_arm": start - arm_vblank,
        "start_ms_after_arm": round((first_us - arm_us) / 1_000, 3),
        "last_ms_after_live_start": round((last_us - live_start) / 1_000, 3) if live_start is not None else None,
        "within_first_scripted_input_hold": inside_first_input_hold,
        "guest_window": edges,
        "guest_vblanks": vblanks,
        "elapsed_seconds": round(seconds, 6),
        "guest_vblank_hz": rate(vblanks, seconds),
        "game_speed_percent": rate(100 * vblanks, seconds * normal_hz),
        "guest_ms_per_vblank": rate(seconds * 1_000, vblanks),
        "guest_top_swap_hz": rate(right[2] - left[2], seconds),
        "guest_bottom_swap_hz": rate(right[3] - left[3], seconds),
        "pica_draws_per_vblank": rate(right[4] - left[4], vblanks),
        "physical_lcd_hz": {panel: rate(count, seconds) for panel, count in flip_counts.items()} if live else None,
        "gate": gate_stats(log, mode, edges),
        "emulator_thread_timing": timing_stats(log, edges),
    }


def read_capture(directory: Path, title: str, mode: Mode, short_vblanks: int = 60) -> dict:
    report_path = directory / f"{title}-report.json"
    log_path = directory / f"{title}-app.log"
    if not report_path.is_file():
        return {"available": False, "reason": "Benchmark report missing.", "report": str(report_path)}
    try:
        original = json.loads(report_path.read_text())
        guest, drm = original["game"], original["drm"]
        edges = {"vblanks": guest["exact_sample_start_end_vblank"],
                 "monotonic_us": guest["exact_sample_start_end_us"]}
        start, end = edges["vblanks"]
        start_us, end_us = edges["monotonic_us"]
        if end <= start or end_us <= start_us:
            raise ValueError("Invalid measured guest time window.")
        seconds = (end_us - start_us) / 1_000_000
        vblanks = end - start
        actual_guest_hz = vblanks / seconds
        panels = drm["lcd"]
        fps = {panel: panels[panel]["fps"] for panel in ("upper", "lower")}
        gap = {panel: panels[panel].get("frame_gap") for panel in ("upper", "lower")}
        audio = original["audio"]
        sampled_panels = original.get("screens", {})
        gpu = original.get("gpu", {})
        log = ANSI_CSI.sub("", log_path.read_text(errors="replace")) if log_path.is_file() else None
        trace = directory / f"{title}-drm.log"
        return {
            "available": True,
            "report": str(report_path),
            "app_log": str(log_path),
            "gpu_driver": original.get("gpu_driver"),
            "internal_resolution": original.get("internal_resolution"),
            "configured_mode_lcd_cap_hz": mode.lcd_cap,
            "benchmark_lcd_preference_hz": original.get("requested_lcd_fps"),
            "diagnostic_draw_bypass": mode.diagnostic_draw_bypass,
            "guest_window": edges,
            "guest_vblanks": vblanks,
            "elapsed_seconds": round(seconds, 6),
            "game_speed_percent": rate(100 * actual_guest_hz, guest["normal_vblank_hz"]),
            "guest_vblank_hz": round(actual_guest_hz, 3),
            "guest_ms_per_vblank": rate(seconds * 1_000, vblanks),
            "guest_top_swap_hz": guest.get("top_guest_swap_hz"),
            "guest_bottom_swap_hz": guest.get("bottom_guest_swap_hz"),
            "pica_draws_per_vblank": rate(guest.get("pica_draws"), vblanks),
            "vulkan_queue_submissions_per_vblank": rate(gpu.get("submitted_batches"), vblanks),
            "physical_lcd_hz": fps,
            "physical_lcd_frame_gap_ms": gap,
            "display_and_dmc_load_percent": {"gpu": drm.get("gpu_load"), "dmc": drm.get("dmc_load")},
            "frequencies_hz": {"gpu": drm.get("gpu_hz"), "dmc": drm.get("dmc_hz"),
                               "cpu": drm["cpu_khz"] * 1_000 if drm.get("cpu_khz") is not None else None},
            "cpu_thread_use_percent": dict((name, use) for use, name in drm.get("threads", [])
                                           if name in ("azahar-rgds", "VulkanWorker")),
            "pcm": {key: audio.get(key) for key in ("held_pcm_frames", "requested_pcm_frames",
                                                    "held_percent", "alsa_xrun_trace_events",
                                                    "alsa_xrun_status_samples")},
            "lcd_scanout_checks": sampled_panels,
            "gate": gate_stats(log, mode, edges) if log is not None else {"complete": False, "reason": "App log missing."},
            "emulator_thread_timing": timing_stats(log, edges) if log is not None else None,
            "short_post_arm_window": short_window(log, trace.read_text(errors="replace") if trace.is_file() else "",
                                                  mode, title, edges, guest["normal_vblank_hz"], short_vblanks)
                                     if log is not None else {"available": False, "reason": "App log missing."},
        }
    except (OSError, KeyError, TypeError, ValueError) as error:
        return {"available": False, "reason": str(error), "report": str(report_path)}


def compare(before: dict, after: dict, intervention: str) -> dict | None:
    if not (before["available"] and after["available"]):
        return None
    same_gpu_and_scale = (before["gpu_driver"], before["internal_resolution"]) == (
        after["gpu_driver"], after["internal_resolution"])
    before_gate, after_gate = before["gate"], after["gate"]
    comparable_gate = all(gate.get("matches_expected_draw_gate", False) for gate in (before_gate, after_gate))
    left_timing, right_timing = (capture["emulator_thread_timing"] or {} for capture in (before, after))
    left_stages = left_timing.get("exclusive_wall_ms_per_vblank", {})
    right_stages = right_timing.get("exclusive_wall_ms_per_vblank", {})
    before_guest, after_guest = before["guest_vblank_hz"], after["guest_vblank_hz"]
    return {
        "intervention": intervention,
        "same_gpu_driver_and_internal_resolution": same_gpu_and_scale,
        "observed_draw_gates_match_modes": comparable_gate,
        "guest_vblank_hz_change": difference(before_guest, after_guest),
        "guest_vblank_relative_change_percent": rate(100 * (after_guest - before_guest), before_guest),
        "guest_game_speed_percentage_points": difference(before["game_speed_percent"], after["game_speed_percent"]),
        "physical_lcd_hz_change": {panel: difference(before["physical_lcd_hz"][panel], after["physical_lcd_hz"][panel])
                                   for panel in ("upper", "lower")},
        "pica_draws_per_vblank_change": difference(before["pica_draws_per_vblank"], after["pica_draws_per_vblank"]),
        "raster_requests_per_vblank_change": difference(before_gate.get("raster_requested_per_vblank"),
                                                        after_gate.get("raster_requested_per_vblank")),
        "vk_draw_execution_per_vblank_change": difference(before_gate.get("vk_draw_executed_per_vblank"),
                                                          after_gate.get("vk_draw_executed_per_vblank")),
        "held_pcm_percentage_points": difference(before["pcm"]["held_percent"], after["pcm"]["held_percent"]),
        "emulator_thread_wall_ms_per_vblank_change": {key: difference(left_stages[key], right_stages[key])
                                                     for key in left_stages if key in right_stages},
        "same_scene_must_be_verified": True,
    }


def compare_short(before: dict, after: dict) -> dict | None:
    options = (before.get("short_post_arm_window", {}), after.get("short_post_arm_window", {}))
    first, last = options
    if not (first.get("available") and last.get("available")):
        return None
    first_timing, last_timing = (option["emulator_thread_timing"] or {} for option in options)
    first_stages = first_timing.get("exclusive_wall_ms_per_vblank", {})
    last_stages = last_timing.get("exclusive_wall_ms_per_vblank", {})
    return {
        "both_within_first_scripted_input_hold": all(option["within_first_scripted_input_hold"] is True for option in options),
        "guest_vblank_hz_change": difference(first["guest_vblank_hz"], last["guest_vblank_hz"]),
        "guest_game_speed_percentage_points": difference(first["game_speed_percent"], last["game_speed_percent"]),
        "pica_draws_per_vblank_change": difference(first["pica_draws_per_vblank"], last["pica_draws_per_vblank"]),
        "raster_requests_per_vblank_change": difference(first["gate"].get("raster_requested_per_vblank"),
                                                        last["gate"].get("raster_requested_per_vblank")),
        "vk_draw_execution_per_vblank_change": difference(first["gate"].get("vk_draw_executed_per_vblank"),
                                                          last["gate"].get("vk_draw_executed_per_vblank")),
        "emulator_thread_wall_ms_per_vblank_change": {key: difference(first_stages[key], last_stages[key])
                                                     for key in first_stages if key in last_stages},
    }


def summarize(root: Path, titles: list[str], short_vblanks: int = 60) -> dict:
    results = {}
    modes = [mode for mode in MODES if mode.name != "raster0" or (root / "probe5-raster0").exists()]
    comparisons = (
        ("baseline", "lcd", "Host presentation pacing with all guest draws intact"),
        ("lcd", "submit", "Omit selected Vulkan draw commands after raster setup"),
        ("submit", "raster", "Move the draw gate ahead of backend rasterizer setup while retaining geometry preparation"),
        ("lcd", "raster0", "Approximate CPU and non-draw ceiling with rasterization omitted"),
    )
    for title in titles:
        runs = {mode.name: read_capture(root / f"probe5-{mode.name}", title, mode, short_vblanks) for mode in modes}
        deltas = {}
        for before, after, intervention in comparisons:
            if before in runs and after in runs:
                result = compare(runs[before], runs[after], intervention)
                if result is not None:
                    result["short_post_arm_comparison"] = compare_short(runs[before], runs[after])
                    deltas[f"{before}_to_{after}"] = result
        results[title] = {"runs": runs, "comparisons": deltas}
    return {
        "short_post_arm_window_vblanks": short_vblanks,
        "titles": results,
        "measurement_notes": [
            "Guest VBlank, each guest screen swap, and each physical LCD flip are separate rates.",
            "The benchmark LCD preference can remain 30 Hz while the host diagnostic gate applies 5 Hz.",
            "Shader, input, or scene divergence can change guest work per VBlank. Match visible play and inspect draw counts before isolating a cause.",
            "Draw gates can change guest-visible pixels and future work. Their results are diagnostics, never a rendering-correctness verdict or an achievable gameplay rate.",
            "GPU utilization is a sampled sensor reading. Vulkan draw-command counters and queue submissions measure different stages.",
            "Optional Vulkan wait, worker wait, and presentation frame scopes measure exclusive wall time on the main emulator thread.",
            "Short windows begin at each run's first complete measured post-arm boundary. Zelda's first input hold is checked against the scripted 3.25-second cutoff.",
        ],
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="Parent directory of probe5-* captures")
    parser.add_argument("--title", choices=TITLES, action="append", help="Title to include, repeatable")
    parser.add_argument("--short-vblanks", choices=(45, 60, 75), type=int, default=60,
                        help="Length of the secondary post-arm guest window")
    args = parser.parse_args()
    print(json.dumps(summarize(args.root, args.title or list(TITLES), args.short_vblanks), indent=2))


if __name__ == "__main__":
    main()
