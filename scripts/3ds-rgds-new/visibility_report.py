#!/usr/bin/env python3
"""Measure conservative PICA draw elimination from an RGDSVIS1 access trace.

The report is an offline conditional proof over the recorded effects. It
preserves every byte at the capture end and every explicit consumer. The
VBlank-bounded estimate also preserves all bytes across frame boundaries.
Neither estimate asserts that a runtime scheduler already skips those draws.
"""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
from collections.abc import Iterator
from dataclasses import dataclass, field
from itertools import islice
import json
import mmap
from pathlib import Path
from struct import Struct

from liveness import ADDRESS_END, Span, union

HEADER = Struct("<8sII")
RECORD = Struct("<IIIIQ")
MAGIC = b"RGDSVIS1"
VRAM_START = 0x18000000
VRAM_SIZE = 0x600000
VBLANK, READ, MAY_WRITE, OVERWRITE, OPAQUE, BEGIN, END, START, DONE, PREDICATE, ABORT = range(1, 12)
SOURCES = {
    1: "scalar_cpu", 2: "cpu_block", 3: "color_attachment", 4: "depth_attachment",
    5: "texture", 6: "vertex_index", 7: "lcd", 8: "pica_command",
    9: "display_transfer", 10: "texture_copy", 11: "memory_fill", 12: "gsp_dma",
    13: "deferred_cache_or_unknown", 14: "unsupported_draw",
    20: "cpu_cache_download", 21: "cpu_cache_invalidation", 22: "cache_reset",
}
PREDICATES = {1: "no_writable_output", 2: "fully_clipped"}
RESOURCE_OPS = {READ: "read", MAY_WRITE: "may_write", OVERWRITE: "must_overwrite", OPAQUE: "opaque"}
DRAW_RESOURCES = frozenset((3, 4, 5, 6))
TRANSFERS = frozenset((9, 10, 12))
RANGE_REPORT_LIMIT = 32
PAGE_SHIFT = 12
PAGE_SIZE = 1 << PAGE_SHIFT
FULL_PAGE = (1 << PAGE_SIZE) - 1
PHYSICAL_SPAN = Span(VRAM_START, VRAM_START + VRAM_SIZE)


def slice_mask(start: int, end: int) -> int:
    return ((1 << (end - start)) - 1) << start


class ByteSet:
    """Exact byte membership, with no per-byte Python container."""

    def __init__(self, size: int, *, full: bool = False):
        self.pages = [FULL_PAGE if full else 0] * (size // PAGE_SIZE)

    @staticmethod
    def page_spans(begin: int, end: int) -> tuple[int, int, int, int]:
        first = begin >> PAGE_SHIFT
        last = (end - 1) >> PAGE_SHIFT
        start = begin & (PAGE_SIZE - 1)
        stop = ((end - 1) & (PAGE_SIZE - 1)) + 1
        return first, last, start, stop

    def add(self, begin: int, end: int) -> None:
        first, last, start, stop = self.page_spans(begin, end)
        pages = self.pages
        if first == last:
            pages[first] |= slice_mask(start, stop)
        else:
            pages[first] |= FULL_PAGE ^ ((1 << start) - 1)
            pages[last] |= (1 << stop) - 1
            if first + 1 < last:
                pages[first + 1:last] = [FULL_PAGE] * (last - first - 1)

    def remove(self, begin: int, end: int) -> None:
        first, last, start, stop = self.page_spans(begin, end)
        pages = self.pages
        if first == last:
            pages[first] &= ~slice_mask(start, stop)
        else:
            pages[first] &= (1 << start) - 1
            pages[last] &= ~((1 << stop) - 1)
            if first + 1 < last:
                pages[first + 1:last] = [0] * (last - first - 1)

    def intersects(self, begin: int, end: int) -> bool:
        first, last, start, stop = self.page_spans(begin, end)
        pages = self.pages
        if first == last:
            return bool((pages[first] >> start) & ((1 << (stop - start)) - 1))
        return bool((pages[first] >> start) or pages[last] & ((1 << stop) - 1)
                    or any(pages[first + 1:last]))

    def totals(self) -> tuple[int, int]:
        size = ranges = 0
        previous_end = False
        for bits in self.pages:
            size += bin(bits).count("1")
            ranges += bin(bits & ~(bits << 1)).count("1") - bool(previous_end and bits & 1)
            previous_end = bool(bits >> (PAGE_SIZE - 1))
        return size, ranges

    def ranges(self) -> Iterator[tuple[int, int]]:
        previous = None
        for index, bits in enumerate(self.pages):
            offset = index * PAGE_SIZE
            while bits:
                start = (bits & -bits).bit_length() - 1
                shifted = bits >> start
                stop = start + (shifted ^ (shifted + 1)).bit_length() - 1
                bits >>= stop
                bits <<= stop
                end = offset + stop
                if previous is not None and previous[1] == offset + start:
                    previous = previous[0], end
                else:
                    if previous is not None:
                        yield previous
                    previous = offset + start, end
        if previous is not None:
            yield previous


@dataclass
class Draw:
    ordinal: int
    reads: dict[int, list[Span]] = field(default_factory=lambda: defaultdict(list))
    writes: list[Span] = field(default_factory=list)
    overwrites: list[Span] = field(default_factory=list)
    opaque: bool = False
    explicit_predicate: bool = False


class Horizon:
    """Track the independent reasons why each VRAM byte may be observed."""

    def __init__(self, frame_bounded: bool):
        self.frame_bounded = frame_bounded
        self.draws: Counter = Counter()
        self.consumers: Counter = Counter()
        self.clears: Counter = Counter()
        self.omitted_by_frame: Counter = Counter()
        self.vblank = 0
        self.reset("segment_end")

    def reset(self, category: str) -> None:
        all_bytes = ByteSet(VRAM_SIZE, full=True)
        # Keep the union separate from provenance, since arbitrary reads can
        # add a second observer to just part of a live range.
        self.live = ByteSet(VRAM_SIZE, full=True)
        self.sources = {category: all_bytes}
        self.last_overwrite = {}

    def read(self, source: int, start: int, stop: int) -> None:
        category = SOURCES[source]
        if category not in self.sources:
            self.sources[category] = ByteSet(VRAM_SIZE)
        self.sources[category].add(start, stop)
        self.live.add(start, stop)

    def overwrite(self, category: str, start: int, stop: int) -> None:
        self.live.remove(start, stop)
        for ranges in self.sources.values():
            ranges.remove(start, stop)
        for ranges in self.last_overwrite.values():
            ranges.remove(start, stop)
        if category not in self.last_overwrite:
            self.last_overwrite[category] = ByteSet(VRAM_SIZE)
        self.last_overwrite[category].add(start, stop)

    def cross_frame(self, frame: int) -> None:
        self.vblank = frame
        if self.frame_bounded:
            self.reset("vblank_boundary")

    def process_draw(self, draw: Draw) -> None:
        writes = union(draw.writes)
        self.draws["total"] += 1
        if draw.opaque:
            self.draws["kept_opaque"] += 1
            self.consumers["opaque"] += 1
            self.reset("opaque_draw")
        elif not writes:
            # An empty set alone may reflect a command with no traced writes.
            # A predicate is separate positive evidence that raster output is
            # impossible. The runtime must preserve the draw's timing effects.
            if draw.explicit_predicate:
                self.draws["predicate_without_writes"] += 1
                for source, spans in draw.reads.items():
                    for span in union(spans):
                        self.read(source, span.start, span.end)
            else:
                self.draws["kept_no_tracked_write"] += 1
                self.consumers["no_tracked_write"] += 1
                self.reset("no_tracked_write")
        elif not any(self.live.intersects(span.start, span.end) for span in writes):
            self.draws["provably_omittable"] += 1
            self.omitted_by_frame[self.vblank] += 1
            for category, ranges in self.last_overwrite.items():
                if any(ranges.intersects(span.start, span.end) for span in writes):
                    self.clears[category] += 1
        else:
            self.draws["kept_live_write"] += 1
            for category, ranges in self.sources.items():
                if any(ranges.intersects(span.start, span.end) for span in writes):
                    self.consumers[category] += 1
            for span in union(draw.overwrites):
                self.overwrite("retained_draw", span.start, span.end)
            for source, spans in draw.reads.items():
                for span in union(spans):
                    self.read(source, span.start, span.end)

    def report(self, certified: bool) -> dict:
        draws = dict(self.draws)
        omittable = self.draws["provably_omittable"]
        if not certified:
            draws.pop("provably_omittable", None)
        return {
            "draws": draws,
            "proven_omittable_draws": omittable if certified else 0,
            "unverified_omittable_draws": omittable if not certified else 0,
            "kept_draw_consumers": dict(self.consumers),
            "omittable_draw_overwrite_sources": dict(self.clears),
            "omittable_draws_by_vblank": dict(sorted(self.omitted_by_frame.items())),
        }


@dataclass
class Validation:
    records: int = 0
    vblanks: list[int] = field(default_factory=list)
    invalid: str | None = None
    events: Counter = field(default_factory=Counter)
    external: Counter = field(default_factory=Counter)
    predicates: Counter = field(default_factory=Counter)
    predicate_draws: int = 0
    runtime_skips: Counter = field(default_factory=Counter)
    predicate_runtime_first: int | None = None
    predicate_runtime_last: int | None = None
    interleaved_draws: int = 0
    opaque_draws: int = 0

    def trace_summary(self) -> dict:
        return {
            "record_count": self.records,
            "vblanks": len(self.vblanks),
            "first_vblank": self.vblanks[0] if self.vblanks else None,
            "last_vblank": self.vblanks[-1] if self.vblanks else None,
            "event_counts": dict(self.events),
            "external_resource_events": dict(self.external),
            "draws_with_interleaved_external_effects": self.interleaved_draws,
            "draws_with_opaque_events": self.opaque_draws,
            "predicate_candidate_draws": self.predicate_draws,
            "predicate_candidates_by_reason": dict(self.predicates),
            "runtime_skipped_draw_calls_by_reason": dict(self.runtime_skips),
            "first_reported_nonzero_runtime_skip_counter": self.predicate_runtime_first,
            "last_reported_nonzero_runtime_skip_counter": self.predicate_runtime_last,
        }


def validate(tape: mmap.mmap) -> Validation:
    result = Validation()
    if len(tape) < HEADER.size or HEADER.unpack_from(tape) != (MAGIC, VRAM_START, VRAM_SIZE):
        result.invalid = "The header does not describe an RGDSVIS1 capture of VRAM."
        return result
    if (len(tape) - HEADER.size) % RECORD.size:
        result.invalid = "The binary trace ends within a partial record."
        return result

    result.records = (len(tape) - HEADER.size) // RECORD.size
    ordinal = None
    previous_draw = None
    segment = None
    closed = False
    external_in_draw = False
    opaque_in_draw = False
    predicate_in_draw = False
    for index in range(result.records):
        kind, source, start, size, data = RECORD.unpack_from(tape, HEADER.size + RECORD.size * index)
        error = None
        if index == 0 and kind != START:
            error = "Missing initial SegmentStart marker."
        elif index == 1 and (kind != VBLANK or segment != data):
            error = "SegmentStart is not followed by its VBlank marker."
        elif kind == START:
            if index:
                error = "Duplicate SegmentStart."
            segment = data
        elif kind == DONE:
            closed = True
            if index + 1 != result.records or index != data or ordinal is not None:
                error = "Done record count or draw boundary mismatch."
        elif kind == ABORT:
            error = "The device marked this capture aborted; no draws can be certified."
        elif kind == VBLANK:
            if ordinal is not None or (result.vblanks and data != result.vblanks[-1] + 1):
                error = "Invalid VBlank order or VBlank inside a draw."
            result.vblanks.append(data)
        elif kind == BEGIN:
            if ordinal is not None or not result.vblanks or (previous_draw is not None and data <= previous_draw):
                error = "Nested, misplaced or unordered DrawBegin marker."
            ordinal = data
            external_in_draw = opaque_in_draw = predicate_in_draw = False
        elif kind == END:
            if ordinal != data:
                error = "DrawEnd does not match an open draw."
            if opaque_in_draw:
                result.opaque_draws += 1
            if external_in_draw:
                result.interleaved_draws += 1
            if predicate_in_draw:
                result.predicate_draws += 1
            ordinal = None
            previous_draw = data
            result.events["draws"] += 1
        elif kind == PREDICATE:
            if ordinal is None or source not in PREDICATES:
                error = "Unknown no-write predicate or marker outside a draw."
            else:
                predicate_in_draw = True
                result.predicates[PREDICATES[source]] += 1
                if data:
                    if result.predicate_runtime_last is not None and data <= result.predicate_runtime_last:
                        error = "Runtime skip counter did not advance."
                    if result.predicate_runtime_first is None:
                        result.predicate_runtime_first = data
                    result.predicate_runtime_last = data
                    result.runtime_skips[PREDICATES[source]] += 1
        elif kind in RESOURCE_OPS:
            category = SOURCES.get(source)
            if category is None:
                error = f"Unknown access source {source}."
            elif kind != OPAQUE and (not size or start + size > ADDRESS_END):
                error = "Invalid byte range or overflowing physical address."
            else:
                name = f"{category}.{RESOURCE_OPS[kind]}"
                result.events[name] += 1
                if ordinal is None:
                    result.external[name] += 1
                elif kind == OPAQUE:
                    opaque_in_draw = True
                elif source not in DRAW_RESOURCES:
                    external_in_draw = True
        else:
            error = f"Unknown record kind {kind}."
        if error:
            result.invalid = f"Record {index}: {error}"
            return result
    if ordinal is not None or not result.vblanks or not closed:
        result.invalid = "The segment lacks a complete VBlank sequence and terminal Done marker."
    return result


def clipped(start: int, size: int) -> tuple[int, int] | None:
    start, stop = max(start, PHYSICAL_SPAN.start), min(start + size, PHYSICAL_SPAN.end)
    return (start - VRAM_START, stop - VRAM_START) if start < stop else None


def physical_range(region: tuple[int, int]) -> dict:
    start, stop = region
    return {"start": f"0x{VRAM_START + start:08x}",
            "end_exclusive": f"0x{VRAM_START + stop:08x}", "size_bytes": stop - start}


def read_overlaps(tape: mmap.mmap, destinations: list[tuple[int, int]]) -> list[Counter]:
    observations = [Counter() for _ in destinations]
    if not destinations:
        return observations

    # Use the touched pages to reject disjoint destinations first. Test exact
    # byte ranges after this lookup so edge reads cannot match a neighbor.
    masks = [0] * (VRAM_SIZE // PAGE_SIZE)
    for index, (start, stop) in enumerate(destinations):
        for page in range(start >> PAGE_SHIFT, ((stop - 1) >> PAGE_SHIFT) + 1):
            masks[page] |= 1 << index

    for kind, source, address, size, _ in RECORD.iter_unpack(memoryview(tape)[HEADER.size:]):
        if kind != READ:
            continue
        region = clipped(address, size)
        if not region:
            continue
        start, stop = region
        first, last, _, _ = ByteSet.page_spans(start, stop)
        potential = masks[first]
        for page in range(first + 1, last + 1):
            potential |= masks[page]
        while potential:
            bit = potential & -potential
            potential ^= bit
            index = bit.bit_length() - 1
            dest_start, dest_stop = destinations[index]
            if start < dest_stop and dest_start < stop:
                observations[index][SOURCES[source]] += 1
    return observations


def describe_physical_accesses(tape: mmap.mmap) -> dict:
    reads: dict[int, ByteSet] = {}
    destinations: dict[int, Counter] = defaultdict(Counter)
    for kind, source, address, size, _ in RECORD.iter_unpack(memoryview(tape)[HEADER.size:]):
        if kind == READ:
            region = clipped(address, size)
            if region:
                if source not in reads:
                    reads[source] = ByteSet(VRAM_SIZE)
                reads[source].add(*region)
        elif kind in (MAY_WRITE, OVERWRITE) and source in TRANSFERS:
            region = clipped(address, size)
            if region:
                destinations[source][region] += 1

    by_read_source = {}
    for source, spans in sorted(reads.items()):
        covered_bytes, count = spans.totals()
        by_read_source[SOURCES[source]] = {
            "unique_bytes": covered_bytes,
            "merged_range_count": count,
            "ranges_truncated": count > RANGE_REPORT_LIMIT,
            "ranges": [physical_range(region) for region in islice(spans.ranges(), RANGE_REPORT_LIMIT)],
        }

    listed = {source: counts.most_common(RANGE_REPORT_LIMIT) for source, counts in sorted(destinations.items())}
    regions = list(dict.fromkeys(region for items in listed.values() for region, _ in items))
    overlaps = dict(zip(regions, read_overlaps(tape, regions)))
    by_transfer_source = {}
    for source, items in listed.items():
        counts = destinations[source]
        entries = []
        for region, write_count in items:
            readers = overlaps[region]
            entries.append({**physical_range(region), "writes": write_count,
                            "overlapping_read_events": sum(readers.values()),
                            "overlapping_reads_by_source": dict(readers)})
        by_transfer_source[SOURCES[source]] = {
            "writes": sum(counts.values()),
            "distinct_destination_ranges": len(counts),
            "ranges_truncated": len(counts) > RANGE_REPORT_LIMIT,
            "destinations": entries,
        }
    return {"physical_read_ranges_by_source": by_read_source,
            "transfer_destinations_by_source": by_transfer_source}


def analyze_trace(tape: mmap.mmap, whole: Horizon, frame: Horizon) -> None:
    draw: Draw | None = None
    pending_read: tuple[int, int, int] | None = None
    horizons = (whole, frame)

    def flush_reads() -> None:
        if pending_read is not None:
            for horizon in horizons:
                horizon.read(*pending_read)

    for offset in range(len(tape) - RECORD.size, HEADER.size - 1, -RECORD.size):
        kind, source, start, size, data = RECORD.unpack_from(tape, offset)
        region = clipped(start, size) if kind in (READ, MAY_WRITE, OVERWRITE) else None
        if kind == READ and draw is None and region and source not in (13, 14):
            begin, stop = region
            if pending_read:
                last_source, last_begin, last_stop = pending_read
                if source == last_source and begin <= last_stop and stop >= last_begin:
                    pending_read = (source, min(begin, last_begin), max(stop, last_stop))
                    continue
                flush_reads()
            pending_read = (source, begin, stop)
            continue

        if pending_read:
            flush_reads()
            pending_read = None

        if kind == END:
            draw = Draw(data)
        elif kind == BEGIN:
            assert draw and draw.ordinal == data
            for horizon in horizons:
                horizon.process_draw(draw)
            draw = None
        elif kind == VBLANK:
            # In reverse, subsequent events belong to the preceding VBlank.
            for horizon in horizons:
                horizon.cross_frame(data - 1)
        elif kind in (START, DONE):
            continue
        elif draw is not None:
            if kind == PREDICATE:
                draw.explicit_predicate = True
            elif kind == OPAQUE or source not in DRAW_RESOURCES:
                # Different engines may observe an intermediate version while
                # a draw is open. Preserve both the draw and pre-draw memory.
                draw.opaque = True
            elif kind in (MAY_WRITE, OVERWRITE) and not (
                PHYSICAL_SPAN.start <= start and start + size <= PHYSICAL_SPAN.end
            ):
                draw.opaque = True
            elif region:
                span = Span(*region)
                if kind == READ:
                    draw.reads[source].append(span)
                else:
                    draw.writes.append(span)
                    if kind == OVERWRITE:
                        draw.overwrites.append(span)
        elif kind == OPAQUE or source in (13, 14):
            for horizon in horizons:
                horizon.reset(f"opaque_{SOURCES[source]}")
        elif kind == OVERWRITE and region:
            for horizon in horizons:
                horizon.overwrite(SOURCES[source], *region)
        elif kind == MAY_WRITE:
            # An external may-write, without a complete draw's resource list,
            # is a barrier. The recorded range alone cannot model its effects.
            for horizon in horizons:
                horizon.reset(f"possible_external_{SOURCES[source]}")

    flush_reads()


def build_report(path: Path) -> dict:
    with path.open("rb") as binary:
        if path.stat().st_size == 0:
            return {"capture_complete": False, "complete_access_trace": False,
                    "proven_omittable_draws": 0, "error": "Empty trace."}
        with mmap.mmap(binary.fileno(), 0, access=mmap.ACCESS_READ) as tape:
            checked = validate(tape)
            report = checked.trace_summary()
            report["capture_complete"] = report["complete_access_trace"] = checked.invalid is None
            if checked.invalid is not None:
                report["error"] = checked.invalid
                report["proven_omittable_draws"] = 0
                return report
            report.update(describe_physical_accesses(tape))
            certified = not checked.events["scalar_cpu.opaque"]
            if not certified:
                report["complete_access_trace"] = False
                report["coverage_limitation"] = (
                    "Opaque scalar CPU execution can hide consumers past individual barrier events."
                )
            across = Horizon(frame_bounded=False)
            frame = Horizon(frame_bounded=True)
            for horizon in (across, frame):
                horizon.vblank = checked.vblanks[-1]
            analyze_trace(tape, across, frame)
            report["whole_segment"] = across.report(certified)
            report["vblank_bounded"] = frame.report(certified)
            report["proven_omittable_draws"] = report["vblank_bounded"]["proven_omittable_draws"]
            return report


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    args = parser.parse_args()
    report = build_report(args.trace)
    print(json.dumps(report, indent=2))
    if not report["capture_complete"]:
        raise SystemExit(2)


if __name__ == "__main__":
    main()
