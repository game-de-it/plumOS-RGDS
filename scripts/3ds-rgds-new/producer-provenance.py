#!/usr/bin/env python3
"""Attribute submitted bytes to the latest observed ARM11 callback write.

Use an app log from the same process as the binary trace because host backing
addresses are process-local. The trace excludes host service and DMA writes,
render-backend writes, and events outside the armed interval. Byte attribution
and absent observed dependencies cannot establish that a block is safe to skip.
"""

import argparse
from array import array
from collections import Counter
from dataclasses import asdict, dataclass, field
import json
import mmap
from pathlib import Path
import struct


RECORD = struct.Struct("<QQQIIII")
READ, WRITE, EXCLUSIVE_READ, EXCLUSIVE_WRITE, SVC, OPAQUE, FRAME, BEGIN, END = range(1, 10)
PAGE_SIZE = 4096
OUTSIDE_PAGE_LIMIT = 2048


@dataclass
class ListSubmission:
    ns: int
    batch: int
    source: str
    physical: int
    host: int
    bytes: int
    tid: int
    submit_pc: int


@dataclass
class Writer:
    tid: int
    descriptor: int
    writes: int = 0
    total_write_bytes: int = 0
    non_list_writes: int = 0
    non_list_write_bytes: int = 0
    consumed_bytes: int = 0
    submitted_bytes: int = 0
    opaque_accesses: int = 0
    svc_calls: int = 0
    guest_reads: int = 0
    guest_read_bytes_in_list_ranges: int = 0
    guest_read_bytes_outside_list_ranges: int = 0
    guest_read_bytes_before_submission: int = 0
    guest_read_bytes_after_submission: int = 0
    guest_read_bytes_by_other_blocks_before_submission: int = 0
    guest_read_bytes_by_other_blocks_after_submission: int = 0
    physical_alias_conflicts: int = 0
    outside_candidate_write_bytes_tracked: int = 0
    outside_candidate_write_bytes_dropped: int = 0
    outside_guest_read_bytes: int = 0
    outside_other_block_read_bytes: int = 0
    outside_other_thread_read_bytes: int = 0
    outside_read_examples: list[dict[str, int]] = field(default_factory=list)


class Page:
    def __init__(self):
        self.wanted = bytearray(PAGE_SIZE)
        self.latest = array("I", [0]) * PAGE_SIZE
        self.consumed = bytearray(PAGE_SIZE)
        self.physical_to_host_deltas = set()


def page_slices(address, width):
    while width:
        page, offset = divmod(address, PAGE_SIZE)
        length = min(width, PAGE_SIZE - offset)
        yield page, offset, offset + length
        address += length
        width -= length


def parse_lists(path):
    events = []
    with path.open(errors="replace") as log:
        for line in log:
            marker = "RGDS PRODUCER LIST "
            if marker not in line:
                continue
            ns, batch, source, physical, host, size, tid, pc = line.split(marker, 1)[1].split()
            event = ListSubmission(
                int(ns), int(batch), source, int(physical, 16),
                int(host, 16), int(size), int(tid), int(pc, 16),
            )
            if not event.host or not 0 < event.bytes <= 128 * 1024 * 1024:
                raise ValueError(f"invalid command list span: {event}")
            events.append(event)
    return sorted(events, key=lambda event: event.ns)


class Provenance:
    def __init__(self, lists):
        self.pages = {}
        self.writers = [None]
        self.writer_ids = {}
        self.list_results = []
        self.alias_conflicts = 0
        self.record_kinds = Counter()

        for event in lists:
            delta = event.physical - event.host
            for index, start, end in page_slices(event.host, event.bytes):
                page = self.pages.get(index)
                if page is None:
                    page = self.pages[index] = Page()
                page.wanted[start:end] = b"\x01" * (end - start)
                page.physical_to_host_deltas.add(delta)

    def writer_id(self, tid, descriptor):
        key = tid, descriptor
        writer_id = self.writer_ids.get(key)
        if writer_id is None:
            writer_id = self.writer_ids[key] = len(self.writers)
            self.writers.append(Writer(tid, descriptor))
        return writer_id

    def access(self, kind, width, descriptor, host, physical, tid):
        self.record_kinds[kind] += 1
        if kind in (OPAQUE, SVC):
            writer = self.writers[self.writer_id(tid, descriptor)]
            if kind == OPAQUE:
                writer.opaque_accesses += 1
            else:
                writer.svc_calls += 1
            return
        if kind not in (READ, WRITE, EXCLUSIVE_READ, EXCLUSIVE_WRITE):
            return
        if width not in (1, 2, 4, 8):
            raise ValueError(f"unexpected access width {width} in record kind {kind}")

        writer_id = self.writer_id(tid, descriptor)
        writer = self.writers[writer_id]
        is_write = kind in (WRITE, EXCLUSIVE_WRITE)
        matched = 0
        alias_conflict = False
        if host:
            for index, start, end in page_slices(host, width):
                page = self.pages.get(index)
                if page is None:
                    continue
                if physical and physical - host not in page.physical_to_host_deltas:
                    alias_conflict = True
                    continue
                for offset in range(start, end):
                    if not page.wanted[offset]:
                        continue
                    matched += 1
                    if is_write:
                        page.latest[offset] = writer_id
                        page.consumed[offset] = 0
                    else:
                        self.observe_read(page, offset, writer_id)
        if alias_conflict:
            self.alias_conflicts += 1
            writer.physical_alias_conflicts += 1
        if is_write:
            writer.writes += 1
            writer.total_write_bytes += width
            writer.non_list_write_bytes += width - matched
            writer.non_list_writes += matched != width
        else:
            writer.guest_reads += 1
            writer.guest_read_bytes_in_list_ranges += matched
            writer.guest_read_bytes_outside_list_ranges += width - matched

    def observe_read(self, page, offset, reader_id):
        producer_id = page.latest[offset]
        if not producer_id:
            return
        producer = self.writers[producer_id]
        if page.consumed[offset]:
            producer.guest_read_bytes_after_submission += 1
            producer.guest_read_bytes_by_other_blocks_after_submission += producer_id != reader_id
        else:
            producer.guest_read_bytes_before_submission += 1
            producer.guest_read_bytes_by_other_blocks_before_submission += producer_id != reader_id

    def submit(self, event):
        coverage = Counter()
        first_reads = Counter()
        for index, start, end in page_slices(event.host, event.bytes):
            page = self.pages[index]
            latest = page.latest[start:end]
            coverage.update(latest)
            for offset, writer_id in enumerate(latest, start=start):
                if writer_id and not page.consumed[offset]:
                    page.consumed[offset] = 1
                    first_reads[writer_id] += 1
        unknown = coverage.pop(0, 0)
        for writer_id, size in coverage.items():
            self.writers[writer_id].submitted_bytes += size
        for writer_id, size in first_reads.items():
            self.writers[writer_id].consumed_bytes += size
        row = asdict(event)
        row["unknown_bytes"] = unknown
        row["newly_consumed_bytes"] = sum(first_reads.values())
        row["writers"] = [
            {"tid": self.writers[index].tid, "descriptor": self.writers[index].descriptor,
             "bytes": size, "newly_consumed_bytes": first_reads[index]}
            for index, size in coverage.most_common()
        ]
        self.list_results.append(row)


def trace_outside_reads(data, provenance):
    candidate_ids = {index for index, writer in enumerate(provenance.writers[1:], 1)
                     if writer.consumed_bytes}
    candidates = {key: index for key, index in provenance.writer_ids.items()
                  if index in candidate_ids}
    outside = {}
    for ns, descriptor, host, virtual, physical, tid, type_size in RECORD.iter_unpack(data):
        kind, width = type_size >> 24, type_size & 0xFFFFFF
        if not host or kind not in (READ, WRITE, EXCLUSIVE_READ, EXCLUSIVE_WRITE):
            continue
        writer_id = candidates.get((tid, descriptor), 0)
        writing = kind in (WRITE, EXCLUSIVE_WRITE)
        for index, start, end in page_slices(host, width):
            page = outside.get(index)
            if not writing:
                if page is not None:
                    record_outside_read(provenance.writers, page, index, start, end, writer_id,
                                        ns, host, virtual, physical, tid, descriptor)
                continue
            list_page = provenance.pages.get(index)
            if writer_id and (list_page is None or 0 in list_page.wanted[start:end]):
                writer = provenance.writers[writer_id]
                num_bytes = end - start
                if list_page is not None:
                    num_bytes -= sum(list_page.wanted[start:end])
                if page is None and len(outside) == OUTSIDE_PAGE_LIMIT:
                    writer.outside_candidate_write_bytes_dropped += num_bytes
                    continue
                if page is None:
                    page = outside[index] = array("I", [0]) * PAGE_SIZE
                writer.outside_candidate_write_bytes_tracked += num_bytes
                for position in range(start, end):
                    page[position] = writer_id if list_page is None or not list_page.wanted[position] else 0
            elif page is not None:
                for position in range(start, end):
                    page[position] = 0
    return len(outside)


def record_outside_read(writers, page, index, start, end, reader_id, ns, host, virtual,
                        physical, tid, descriptor):
    first_examples = {}
    for position in range(start, end):
        producer_id = page[position]
        if not producer_id:
            continue
        producer = writers[producer_id]
        producer.outside_guest_read_bytes += 1
        if producer_id == reader_id:
            continue
        producer.outside_other_block_read_bytes += 1
        producer.outside_other_thread_read_bytes += producer.tid != tid
        first_examples.setdefault(producer_id, position)
    for producer_id, position in first_examples.items():
        producer = writers[producer_id]
        examples = producer.outside_read_examples
        if len(examples) == 4:
            if producer.tid == tid:
                continue
            # Keep cross-thread consumers when the example budget is full.
            same_tid = next((i for i, example in enumerate(examples) if example["reader_tid"] == producer.tid), None)
            if same_tid is None:
                continue
            del examples[same_tid]
        address = index * PAGE_SIZE + position
        offset = address - host
        example = {
            "ns": ns,
            "reader_tid": tid,
            "reader_descriptor": descriptor,
            "host": address,
            "virtual": virtual + offset,
            "physical": physical + offset if physical else 0,
        }
        examples.append(example)


def analyze(trace, log, outside_reads=False):
    with trace.open("rb") as file:
        if file.read(1) == b"":
            raise ValueError("empty writer trace")
        with mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as data:
            if len(data) % RECORD.size or len(data) < 2 * RECORD.size:
                raise ValueError("incomplete writer trace record")
            first = RECORD.unpack_from(data)
            last = RECORD.unpack_from(data, len(data) - RECORD.size)
            if first[-1] >> 24 != BEGIN or last[-1] >> 24 != END:
                raise ValueError("writer trace lacks begin/end records")
            begin, end = first[0], last[0]
            capture_reads = bool(first[-1] & 0xFFFFFF)
            lists = [event for event in parse_lists(log) if begin <= event.ns < end]
            list_timestamps = {event.ns for event in lists}
            provenance = Provenance(lists)
            next_list = 0
            last_timestamp = begin
            frames = []
            timestamp_ties = 0
            for ns, descriptor, host, _, physical, tid, type_size in RECORD.iter_unpack(data):
                if ns < last_timestamp:
                    raise ValueError("writer timestamps are out of order")
                last_timestamp = ns
                kind, width = type_size >> 24, type_size & 0xFFFFFF
                while next_list < len(lists) and lists[next_list].ns <= ns:
                    provenance.submit(lists[next_list])
                    next_list += 1
                if kind in (WRITE, EXCLUSIVE_WRITE):
                    timestamp_ties += ns in list_timestamps
                if kind == FRAME:
                    frames.append(ns)
                provenance.access(kind, width, descriptor, host, physical, tid)
            outside_pages = trace_outside_reads(data, provenance) if outside_reads and capture_reads else None
    if not lists:
        raise ValueError("no command list events in the writer capture interval")
    status = {0: "frames", 1: "limit", 2: "io"}.get(last[-1] & 0xFFFFFF, "unknown")
    candidates = sorted(
        (writer for writer in provenance.writers[1:] if writer.consumed_bytes),
        key=lambda writer: (-writer.consumed_bytes, writer.tid, writer.descriptor),
    )
    result = {
        "trace": str(trace),
        "log": str(log),
        "begin_ns": begin,
        "end_ns": end,
        "duration_ms": (end - begin) / 1_000_000,
        "status": status,
        "complete_frames": len(frames),
        "frame_ns": frames,
        "captured_guest_reads": capture_reads,
        "outside_guest_reads_analyzed": outside_pages is not None,
        "outside_guest_read_pages_tracked": outside_pages,
        "outside_guest_read_page_limit": OUTSIDE_PAGE_LIMIT,
        "record_count": sum(provenance.record_kinds.values()),
        "captured_guest_writes": provenance.record_kinds[WRITE] + provenance.record_kinds[EXCLUSIVE_WRITE],
        "captured_guest_read_count": provenance.record_kinds[READ] + provenance.record_kinds[EXCLUSIVE_READ],
        "captured_svc_calls": provenance.record_kinds[SVC],
        "captured_opaque_accesses": provenance.record_kinds[OPAQUE],
        "physical_alias_conflicts": provenance.alias_conflicts,
        "timestamp_ties_with_writes": timestamp_ties,
        "observed_blocks": len(provenance.writer_ids),
        "list_submissions": len(provenance.list_results),
        "submitted_bytes": sum(row["bytes"] for row in provenance.list_results),
        "unknown_bytes": sum(row["unknown_bytes"] for row in provenance.list_results),
        "unique_traced_bytes_consumed": sum(writer.consumed_bytes for writer in candidates),
        "writers": [asdict(writer) for writer in candidates],
        "lists": provenance.list_results,
    }
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("log", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--outside-reads", action="store_true",
                        help="track later guest reads from candidate writes outside the submitted ranges")
    args = parser.parse_args()
    result = analyze(args.trace, args.log, args.outside_reads)
    data = json.dumps(result, indent=2) + "\n"
    if args.json:
        args.json.write_text(data)
    else:
        print(data, end="")


if __name__ == "__main__":
    main()
