#!/usr/bin/env python3
"""Estimate CPU time in verified guest command-list writer blocks."""

import argparse
from collections import Counter
import importlib.util
import json
from pathlib import Path
import re
import sys

FRAME_TIMES = re.compile(r"RGDS NEW FRAME (\d+) (\d+)")
LIVE_START = re.compile(r"(\d+\.\d+): tracing_mark_write: LIVE_START")


def load_local(name):
    path = Path(__file__).with_name(f"{name}.py")
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def writer_index(*provenance_runs):
    writers = {}
    for provenance in provenance_runs:
        for writer in provenance["writers"]:
            if writer["consumed_bytes"] <= 0:
                continue
            descriptor = writer["descriptor"]
            key = writer["tid"], int(descriptor, 16) if isinstance(descriptor, str) else descriptor
            mixed = any(writer.get(field, 0) for field in
                        ("non_list_writes", "opaque_accesses", "svc_calls"))
            if mixed:
                writers[key] = "mixed_writer"
            else:
                writers.setdefault(key, "list_writer")
    return writers


def classify(profile, start_us, end_us, vblanks, writers):
    start_ns, end_ns = start_us * 1_000, end_us * 1_000
    observed_start = max(start_ns, profile.start_ns)
    observed_end = min(end_ns, profile.end_ns)
    covered_ns = max(0, observed_end - observed_start)
    counts = Counter({label: 0 for label in
                      ("list_writer", "mixed_writer", "other_guest", "no_guest_thread", "host_or_unmapped")})
    writer_hits = Counter()
    for sample in profile.window(observed_start, observed_end):
        if sample.block is None:
            counts["host_or_unmapped"] += 1
        elif not sample.guest_tid:
            counts["no_guest_thread"] += 1
        else:
            key = sample.guest_tid, sample.block.descriptor
            label = writers.get(key, "other_guest")
            counts[label] += 1
            if label != "other_guest":
                writer_hits[key] += 1

    sample_ms = profile.period_ns / 1_000_000
    complete_window = covered_ns >= end_ns - start_ns - profile.period_ns
    normalized = ({label: round(count * sample_ms / vblanks, 4) for label, count in counts.items()}
                  if complete_window else None)
    return dict(guest_vblanks=vblanks, elapsed_ms=(end_ns - start_ns) / 1_000_000,
                observed_ms=covered_ns / 1_000_000, complete_window=complete_window,
                sampling_period_ms=sample_ms, lost_samples_in_run=profile.lost,
                samples=dict(counts), estimated_cpu_ms_per_guest_vblank=normalized,
                estimated_writer_cpu_ms_per_guest_vblank=(
                    round((counts["list_writer"] + counts["mixed_writer"]) * sample_ms / vblanks, 4)
                    if normalized is not None else None),
                one_sample_ms_per_guest_vblank=round(sample_ms / vblanks, 5),
                distinct_writers_in_samples=len(writer_hits),
                top_writer_blocks=[dict(tid=tid, descriptor=f"{descriptor:016x}", samples=count,
                                        category=writers[tid, descriptor])
                                   for (tid, descriptor), count in writer_hits.most_common(12)])


def covered_interval(profile, interval, frame_log):
    first_frame, last_frame = interval["vblanks"]
    frame_times = ((int(stamp), int(frame)) for stamp, frame in FRAME_TIMES.findall(frame_log))
    eligible = [(stamp, frame) for stamp, frame in frame_times
                if first_frame <= frame <= last_frame and profile.start_ns <= stamp * 1_000 <= profile.end_ns]
    if len(eligible) < 2:
        return None
    (first_us, first), (last_us, last) = eligible[0], eligible[-1]
    if first < last:
        return dict(vblanks=[first, last], monotonic_us=[first_us, last_us])
    return None


def held_interval(drm_log, frame_log, start_ms, end_ms, length):
    marker = LIVE_START.search(drm_log)
    if marker is None:
        return None
    origin = round(float(marker[1]) * 1_000_000)
    start_us, end_us = origin + start_ms * 1_000, origin + end_ms * 1_000
    frames = {int(frame): int(stamp) for stamp, frame in FRAME_TIMES.findall(frame_log)
              if start_us <= int(stamp) <= end_us}
    for frame, time in frames.items():
        if frame + length in frames:
            return dict(vblanks=[frame, frame + length], monotonic_us=[time, frames[frame + length]],
                        offsets_from_input_ms=[round((time - origin) / 1_000, 3),
                                               round((frames[frame + length] - origin) / 1_000, 3)])
    return None


def evaluate(profile_run, title, writers, jit):
    root = profile_run / title
    summary = json.loads((profile_run / "summary.json").read_text())[title]
    windows = [("cold", root, summary["cold"])]
    if title == "zelda":
        repeats = sorted(path for path in root.glob("zelda-repeat-*")
                         if (path / f"{title}-report.json").is_file())
        if len(repeats) != len(summary["warm"]):
            raise ValueError("Zelda repeat summaries do not match the sampled captures")
        windows.extend((path.name, path, report) for path, report in zip(repeats, summary["warm"]))
    result = {}
    for label, path, report in windows:
        frame_log = (path / f"{title}-app.log").read_text(errors="replace")
        app_path = root / "producer-threads.log"
        if not app_path.is_file():
            app_path = root / f"{title}-complete-app.log"
        if not app_path.is_file():
            app_path = path / f"{title}-app.log"
        profile = jit.read_profile(path / "producer-pc.log", root / "producer.jit", thread_log=app_path)
        original = json.loads((path / f"{title}-report.json").read_text())["game"]
        intervals = {
            "full": dict(vblanks=original["exact_sample_start_end_vblank"],
                         monotonic_us=original["exact_sample_start_end_us"]),
        }
        for name in ("initial_input", "initial_input_30"):
            if report[name].get("available"):
                intervals[name] = report[name]["guest_window"]
        if title == "zelda" and label != "cold":
            drm_log = (path / f"{title}-drm.log").read_text(errors="replace")
            scroll = held_interval(drm_log, frame_log, 1_250, 3_250, 45)
            if scroll:
                intervals["scroll_input_45"] = scroll
        result[label] = {}
        for name, interval in intervals.items():
            first_frame, last_frame = interval["vblanks"]
            start_us, end_us = interval["monotonic_us"]
            measurement = classify(profile, start_us, end_us, last_frame - first_frame, writers)
            measurement["guest_window"] = interval
            if not measurement["complete_window"]:
                covered = covered_interval(profile, interval, frame_log)
                if covered is not None:
                    start_us, end_us = covered["monotonic_us"]
                    first_frame, last_frame = covered["vblanks"]
                    measurement["profile_covered_interval"] = covered
                    measurement["profile_covered_values"] = classify(
                        profile, start_us, end_us, last_frame - first_frame, writers)
            result[label][name] = measurement
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile_run", type=Path)
    parser.add_argument("provenance_run", type=Path)
    parser.add_argument("--additional-provenance", action="append", default=[], type=Path,
                        help="include any additional per-title provenance.json captures")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--title", action="append", choices=("kart", "zelda"))
    args = parser.parse_args()
    jit = load_local("producer-map")
    result = {}
    for title in args.title or ("kart", "zelda"):
        primary = args.provenance_run / title / "provenance.json"
        sources = [primary]
        sources.extend(path / title / "provenance.json" for path in args.additional_provenance
                       if (path / title / "provenance.json").is_file())
        writers = writer_index(*(json.loads(source.read_text()) for source in sources))
        result[title] = evaluate(args.profile_run, title, writers, jit)
    args.output.write_text(json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
