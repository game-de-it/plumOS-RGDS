#!/usr/bin/env python3
"""Join captured guest RAM stores, PICA inputs and a separate ARM11 CPU sample.

Only an observed consumer and the latest observed ARM store to its backing
bytes establish a direct label. A guest read establishes an additional
memory dependency, not the purpose of the reader or full register data flow.
Unattributed guest execution may include game logic or drawing preparation.
"""

import argparse
from array import array
from collections import Counter, defaultdict
from dataclasses import dataclass
import importlib.util
import json
import mmap
from pathlib import Path
import sys


def load_local(name):
    spec = importlib.util.spec_from_file_location(name, Path(__file__).with_name(f"{name}.py"))
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


PRODUCER = load_local("producer-provenance")
WINDOWS = load_local("producer-report")
JIT = load_local("producer-map")
PAGE_SIZE = PRODUCER.PAGE_SIZE
LIST, VERTEX, INDEX, STATE = (1, 2, 4, 8)
RESOURCE_RECORDS = {10: VERTEX, 11: INDEX, 12: STATE}
RESOURCE_NAMES = {LIST: "command_list", VERTEX: "vertex", INDEX: "index", STATE: "draw_state"}
READS = (PRODUCER.READ, PRODUCER.EXCLUSIVE_READ)
WRITES = (PRODUCER.WRITE, PRODUCER.EXCLUSIVE_WRITE)
MEMORY_EVENTS = (*READS, *WRITES)
MAX_DEPENDENCY_PAGES = 8192


@dataclass(frozen=True)
class Span:
    category: int
    origin: str
    address: int
    physical: int
    size: int


class RenderPage:
    def __init__(self):
        self.wanted = bytearray(PAGE_SIZE)
        self.last = None
        self.deltas = set()


def decode(record):
    stamp, descriptor, host, _, physical, tid, packed = record
    return stamp, (tid, descriptor), host, physical, packed >> 24, packed & 0xFFFFFF


def span_for(kind, host, physical, size):
    category = RESOURCE_RECORDS[kind]
    return Span(category, RESOURCE_NAMES[category], host, physical, size)


def resource_labels(mask):
    return [label for bit, label in RESOURCE_NAMES.items() if bit & mask]


class RenderAttribution:
    def __init__(self):
        self.pages = {}
        self.actions = {}
        self.observed = defaultdict(Counter)
        self.attributed_actions = {}
        self.timestamp_ties = 0
        self.alias_mismatches = 0

    def reserve(self, span):
        if not span.address or not span.size:
            return
        delta = span.physical - span.address
        for index, start, end in PRODUCER.page_slices(span.address, span.size):
            page = self.pages.get(index)
            if page is None:
                page = self.pages[index] = RenderPage()
            page.wanted[start:end] = b"\x01" * (end - start)
            if span.physical:
                page.deltas.add(delta)

    def write(self, action, key, host, physical, size):
        if not host:
            return
        delta = physical - host
        for index, start, end in PRODUCER.page_slices(host, size):
            page = self.pages.get(index)
            if page is None:
                continue
            if physical and page.deltas and delta not in page.deltas:
                self.alias_mismatches += 1
                continue
            for offset in range(start, end):
                if page.wanted[offset]:
                    if page.last is None:
                        page.last = array("I", [0]) * PAGE_SIZE
                    page.last[offset] = action
                    self.actions.setdefault(action, key)

    def consume(self, span):
        counts = self.observed[span.origin]
        counts["events"] += 1
        counts["bytes"] += span.size
        matched = 0
        if not span.address:
            return
        for index, start, end in PRODUCER.page_slices(span.address, span.size):
            page = self.pages[index]
            if page.last is None:
                continue
            for action, count in Counter(page.last[start:end]).items():
                if action:
                    self.attributed_actions[action] = self.attributed_actions.get(action, 0) | span.category
                    matched += count
        counts["matched_bytes"] += matched
        counts["matched_events"] += bool(matched)

    def writers(self):
        masks = {}
        stores = Counter()
        for action, mask in self.attributed_actions.items():
            key = self.actions[action]
            masks[key] = masks.get(key, 0) | mask
            stores[key] += 1
        return masks, stores


def guest_dependencies(raw, direct_actions):
    """Track later CPU reads and observed reads preceding a qualifying store."""
    latest = {}
    writers = [None]
    key_ids = {}
    read_dependencies = Counter()
    upstream_blocks = Counter()
    direct_to_guest = Counter()
    pending_reads = Counter()
    pending_key = None
    dropped_writes = 0
    for action, record in enumerate(PRODUCER.RECORD.iter_unpack(raw), start=1):
        _, key, host, _, kind, size = decode(record)
        if kind not in MEMORY_EVENTS:
            if kind in (PRODUCER.SVC, PRODUCER.OPAQUE, PRODUCER.FRAME):
                pending_reads.clear()
                pending_key = None
            continue
        if pending_key != key:
            pending_key = key
            pending_reads.clear()
        if not host:
            continue
        if kind in WRITES:
            writer_id = key_ids.get(key)
            if writer_id is None:
                writer_id = key_ids[key] = len(writers)
                writers.append(key)
            is_direct = action in direct_actions
            if is_direct:
                upstream_blocks.update(pending_reads)
                pending_reads.clear()
            tag = (writer_id << 1) | is_direct
            for index, start, end in PRODUCER.page_slices(host, size):
                page = latest.get(index)
                if page is None:
                    if len(latest) >= MAX_DEPENDENCY_PAGES:
                        dropped_writes += end - start
                        continue
                    page = latest[index] = array("I", [0]) * PAGE_SIZE
                for offset in range(start, end):
                    page[offset] = tag
            continue
        for index, start, end in PRODUCER.page_slices(host, size):
            page = latest.get(index)
            if page is None:
                continue
            for tag, count in Counter(page[start:end]).items():
                if not tag:
                    continue
                writer = writers[tag >> 1]
                if writer != key:
                    read_dependencies[writer] += count
                    pending_reads[writer] += count
                    if tag & 1:
                        direct_to_guest[writer] += count
    return read_dependencies, upstream_blocks, direct_to_guest, len(latest), dropped_writes


def provenance(trace, app_log):
    with trace.open("rb") as source, mmap.mmap(source.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        if len(raw) % PRODUCER.RECORD.size or len(raw) < 2 * PRODUCER.RECORD.size:
            raise ValueError(f"{trace}: incomplete trace")
        begin, _, _, _, marker, reads = decode(PRODUCER.RECORD.unpack_from(raw))
        end, _, _, _, trailer, status = decode(PRODUCER.RECORD.unpack_from(raw, len(raw) - PRODUCER.RECORD.size))
        if marker != PRODUCER.BEGIN or trailer != PRODUCER.END:
            raise ValueError(f"{trace}: missing trace boundary")
        lists = [(item.ns, Span(LIST, item.source, item.host, item.physical, item.bytes))
                 for item in PRODUCER.parse_lists(app_log) if begin <= item.ns < end]
        direct = RenderAttribution()
        for _, span in lists:
            direct.reserve(span)
        for record in PRODUCER.RECORD.iter_unpack(raw):
            _, _, host, physical, kind, size = decode(record)
            if kind in RESOURCE_RECORDS:
                direct.reserve(span_for(kind, host, physical, size))
        consumes = iter(lists)
        next_list = next(consumes, None)
        frames = []
        last_ns = begin
        last_write_ns = None
        for action, record in enumerate(PRODUCER.RECORD.iter_unpack(raw), start=1):
            ns, key, host, physical, kind, size = decode(record)
            if ns < last_ns:
                raise ValueError(f"{trace}: nonmonotonic trace at record {action}")
            last_ns = ns
            while next_list is not None and next_list[0] <= ns:
                direct.consume(next_list[1])
                direct.timestamp_ties += next_list[0] == ns and kind in WRITES
                next_list = next(consumes, None)
            if kind in WRITES:
                direct.write(action, key, host, physical, size)
                last_write_ns = ns
            elif kind in RESOURCE_RECORDS:
                direct.consume(span_for(kind, host, physical, size))
                direct.timestamp_ties += last_write_ns == ns
            elif kind == PRODUCER.FRAME:
                frames.append(ns)
        if next_list is not None:
            raise ValueError(f"{trace}: incomplete command-list time coverage")
        masks, stores = direct.writers()
        guests, upstream, gpu_and_guest = Counter(), Counter(), Counter()
        pages = dropped = 0
        if reads:
            guests, upstream, gpu_and_guest, pages, dropped = guest_dependencies(raw, direct.attributed_actions)
    writers = [
        dict(tid=tid, descriptor=descriptor, resources=resource_labels(masks.get(key, 0)),
             attributed_store_events=stores[key], read_by_other_guest_block_bytes=guests[key],
             observed_before_resource_writer_bytes=upstream[key],
             direct_resource_bytes_read_by_guest=gpu_and_guest[key])
        for key in sorted(masks.keys() | guests.keys() | upstream.keys())
        for tid, descriptor in [key]
    ]
    return dict(trace=str(trace), app_log=str(app_log), begin_ns=begin, end_ns=end, trace_status=status,
                frames_ns=frames, recorded_guest_reads=bool(reads), resources=dict(direct.observed),
                physical_alias_mismatches=direct.alias_mismatches, equal_timestamp_events=direct.timestamp_ties,
                dependency_pages=pages, dependency_write_bytes_untracked=dropped, writers=writers)


def index_writers(paths):
    result = {}
    for path in paths:
        for writer in json.loads(path.read_text())["writers"]:
            key = writer["tid"], writer["descriptor"]
            row = result.setdefault(key, dict(resources=set(), guest=False, upstream=False, gpu_and_guest=False))
            row["resources"].update(writer["resources"])
            row["guest"] |= bool(writer["read_by_other_guest_block_bytes"])
            row["upstream"] |= bool(writer["observed_before_resource_writer_bytes"])
            row["gpu_and_guest"] |= bool(writer["direct_resource_bytes_read_by_guest"])
    return result


def render_category(resources):
    direct_list = "command_list" in resources
    direct_state = "draw_state" in resources
    direct_geometry = bool(resources & {"vertex", "index"})
    owners = []
    if direct_list:
        owners.append("list")
    if direct_state:
        owners.append("state")
    if direct_geometry:
        owners.append("geometry")
    return "+".join(owners)


def scale_samples(counts, ms_per_sample, frames):
    return {label: round(value * ms_per_sample / frames, 4) for label, value in counts.items()}


def sample_window(sample, window, writers):
    counts = Counter()
    observed = Counter()
    top_unknown = Counter()
    start, end = (time * 1000 for time in window["monotonic_us"])
    first_frame, last_frame = window["vblanks"]
    for hit in sample.window(start, end):
        if hit.block is None:
            counts["host_or_unmapped"] += 1
        elif not hit.guest_tid:
            counts["guest_without_thread"] += 1
        else:
            key = hit.guest_tid, hit.block.descriptor
            row = writers.get(key)
            if row and row["resources"]:
                resources = row["resources"]
                counts[render_category(resources)] += 1
                observed["direct_any"] += 1
                for resource in resources:
                    observed[resource] += 1
                if row["guest"]:
                    observed["resource_writer_also_observed_guest_dependency"] += 1
                if row["gpu_and_guest"]:
                    observed["same_resource_output_also_observed_guest_read"] += 1
            elif row and row["upstream"]:
                counts["read_before_resource_store"] += 1
            elif row and row["guest"]:
                counts["guest_dependency_without_observed_render_consumer"] += 1
            else:
                counts["unclassified_guest"] += 1
                top_unknown[key] += 1
    frames = last_frame - first_frame
    full = sample.start_ns <= start and end <= sample.end_ns
    ms_per_sample = sample.period_ns / 1_000_000
    wall_ms = (end - start) / 1_000_000
    return dict(window=window, guest_vblanks=frames, full_sample_coverage=full, lost_samples=sample.lost,
                elapsed_ms=wall_ms, sample_period_ms=ms_per_sample,
                samples=dict(counts),
                estimated_cpu_ms_per_vblank=scale_samples(counts, ms_per_sample, frames) if full else None,
                overlapping_render_samples=dict(observed),
                overlapping_render_ms_per_vblank=scale_samples(observed, ms_per_sample, frames) if full else None,
                top_unclassified=[dict(tid=tid, descriptor=f"{descriptor:016x}", samples=count)
                                  for (tid, descriptor), count in top_unknown.most_common(12)])


def profile(run, trace_roots, titles):
    summary = json.loads((run / "summary.json").read_text())
    result = {}
    for title in titles:
        if title not in summary:
            continue
        paths = [root / title / "prep-provenance.json" for root in trace_roots
                 if (root / title / "prep-provenance.json").is_file()]
        if not paths:
            raise ValueError(f"{title}: no prep-provenance.json supplied")
        writers = index_writers(paths)
        directory = run / title
        threads = directory / "producer-threads.log"
        if not threads.is_file():
            threads = directory / f"{title}-complete-app.log"
        candidates = [("cold", directory, summary[title]["cold"])]
        if title == "zelda":
            repeats = [path for path in sorted(directory.glob("zelda-repeat-*"))
                       if (path / f"{title}-report.json").is_file()]
            if len(repeats) != len(summary[title]["warm"]):
                raise ValueError(f"{title}: profile folders do not match summary")
            candidates.extend((path.name, path, data) for path, data in zip(repeats, summary[title]["warm"]))
        result[title] = {}
        for label, folder, data in candidates:
            sample = JIT.read_profile(folder / "producer-pc.log", directory / "producer.jit", thread_log=threads)
            frame_log = (folder / f"{title}-app.log").read_text(errors="replace")
            original = json.loads((folder / f"{title}-report.json").read_text())["game"]
            intervals = {"full": dict(vblanks=original["exact_sample_start_end_vblank"],
                                      monotonic_us=original["exact_sample_start_end_us"])}
            for name in ("initial_input", "initial_input_30"):
                if data[name].get("available"):
                    intervals[name] = data[name]["guest_window"]
            if title == "zelda" and label != "cold":
                drm_log = (folder / f"{title}-drm.log").read_text(errors="replace")
                scroll = WINDOWS.held_interval(drm_log, frame_log, 1_250, 3_250, 45)
                if scroll is not None:
                    intervals["scroll_input_45"] = scroll
            measurements = {}
            for name, window in intervals.items():
                measurement = sample_window(sample, window, writers)
                if not measurement["full_sample_coverage"]:
                    covered = WINDOWS.covered_interval(sample, window, frame_log)
                    if covered is not None and covered != window:
                        measurement["profile_covered_interval"] = sample_window(sample, covered, writers)
                measurements[name] = measurement
            result[title][label] = measurements
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="mode", required=True)
    trace = sub.add_parser("provenance", help="classify stores from matching trace and emulator log")
    trace.add_argument("trace", type=Path)
    trace.add_argument("app_log", type=Path)
    trace.add_argument("--output", type=Path, required=True)
    sample = sub.add_parser("profile", help="attribute sampled CPU from matching title and scene")
    sample.add_argument("run", type=Path)
    sample.add_argument("trace_roots", nargs="+", type=Path)
    sample.add_argument("--title", action="append", choices=("kart", "zelda"))
    sample.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.mode == "provenance":
        result = provenance(args.trace, args.app_log)
    else:
        result = profile(args.run, args.trace_roots, args.title or ("kart", "zelda"))
    args.output.write_text(json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
