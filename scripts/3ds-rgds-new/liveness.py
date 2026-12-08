#!/usr/bin/env python3
"""Plan render-work removal from complete PICA memory-access events.

Ranges are physical byte intervals [start, end). A producer's writes describe
what it may change. Overwrites describe what it is guaranteed to replace
without depending on the old destination, including pixel coverage and masks.
If sampling, blending, depth/stencil, or CPU effects are uncertain, record the
possible reads or mark the event opaque. Side effects such as interrupts must
be represented separately from the optional draw or marked required.

Use `plan` on a normalized JSON access trace. It needs `state` (the allowed
memory ranges) and `events` (objects with name, reads, writes, overwrites,
required and opaque fields), with `complete_access_trace` set to true after
accounting for all operations. Unknown operations must be marked opaque.
Reads/writes/overwrites are arrays of [start,end] pairs. An omitted live_out
preserves all state at the end. An explicit
live_out is only valid when the caller can prove that the remaining bytes
cannot be observed before they are overwritten or destroyed.

Use `audit-pica` to inspect earlier RGDSPICA captures. Those files lack the
resource access and initial state information required by the planner.
"""

from __future__ import annotations

import argparse
from collections import Counter
from dataclasses import dataclass
import json
from pathlib import Path
from struct import Struct
from typing import Iterable

ADDRESS_END = 1 << 32
TRACE_MAGIC = b"RGDSPICA\x01\0\0\0"
TRACE_EVENT = Struct("<IIIII")
TRACE_OPS = (
    "start", "command_list", "register", "fill", "transfer", "screen_swap",
    "end", "dma", "color_fill",
)


@dataclass(frozen=True, order=True)
class Span:
    start: int
    end: int

    def __post_init__(self) -> None:
        if type(self.start) is not int or type(self.end) is not int:
            raise ValueError("Range limits must be integers")
        if not 0 <= self.start < self.end <= ADDRESS_END:
            raise ValueError(f"Invalid physical byte range {self.start:#x}…{self.end:#x}")


@dataclass(frozen=True)
class Event:
    name: str
    reads: tuple[Span, ...] = ()
    writes: tuple[Span, ...] = ()
    overwrites: tuple[Span, ...] = ()
    required: bool = False
    opaque: bool = False

    def __post_init__(self) -> None:
        if not isinstance(self.name, str) or not self.name:
            raise ValueError("An access event needs a name")
        if type(self.required) is not bool or type(self.opaque) is not bool:
            raise ValueError(f"{self.name}: required and opaque must be booleans")


@dataclass(frozen=True)
class Decision:
    keep: bool
    reason: str


def union(spans: Iterable[Span]) -> tuple[Span, ...]:
    result: list[Span] = []
    for span in sorted(spans):
        if result and span.start <= result[-1].end:
            previous = result[-1]
            result[-1] = Span(previous.start, max(previous.end, span.end))
        else:
            result.append(span)
    return tuple(result)


def subtract(spans: tuple[Span, ...], cuts: tuple[Span, ...]) -> tuple[Span, ...]:
    result: list[Span] = []
    for span in spans:
        start = span.start
        for cut in cuts:
            if cut.end <= start:
                continue
            if cut.start >= span.end:
                break
            if start < cut.start:
                result.append(Span(start, cut.start))
            start = max(start, cut.end)
            if start >= span.end:
                break
        if start < span.end:
            result.append(Span(start, span.end))
    return tuple(result)


def intersects(left: tuple[Span, ...], right: tuple[Span, ...]) -> bool:
    i = j = 0
    while i < len(left) and j < len(right):
        a, b = left[i], right[j]
        if a.end <= b.start:
            i += 1
        elif b.end <= a.start:
            j += 1
        else:
            return True
    return False


def analyze(
    events: Iterable[Event],
    state: Iterable[Span],
    live_out: Iterable[Span] | None = None,
) -> tuple[Decision, ...]:
    """Retain work that can affect a later observed byte, or a side effect."""
    bounds = union(state)
    if not bounds:
        raise ValueError("State bounds cannot be empty")
    live = bounds if live_out is None else union(live_out)
    if subtract(live, bounds):
        raise ValueError("live_out outside state bounds")

    decisions = []
    for event in reversed(tuple(events)):
        reads, writes, overwrites = (union(ranges) for ranges in
                                      (event.reads, event.writes, event.overwrites))
        if subtract(union((*reads, *writes, *overwrites)), bounds):
            raise ValueError(f"{event.name}: access outside state bounds")
        if subtract(overwrites, writes):
            raise ValueError(f"{event.name}: overwrite outside declared writes")
        if event.opaque:
            # An untracked GPU/CPU access can see any existing byte. Ignore
            # implicit kills at this boundary, even if some writes are known.
            live = bounds
            decisions.append(Decision(True, "unknown resource access"))
        elif event.required or intersects(writes, live):
            live = union((*subtract(live, overwrites), *reads))
            decisions.append(Decision(True, "required event" if event.required else "live write"))
        else:
            decisions.append(Decision(False, "no observable output"))
    return tuple(reversed(decisions))


def pica_audit(path: Path) -> dict:
    """Read the archived command log, without inferring missing memory effects."""
    counts: Counter[str] = Counter()
    payload: Counter[str] = Counter()
    current_frame = None
    with path.open("rb") as stream:
        length = stream.seek(0, 2)
        stream.seek(0)
        if stream.read(len(TRACE_MAGIC)) != TRACE_MAGIC:
            raise ValueError(f"{path}: invalid RGDSPICA header")
        while header := stream.read(TRACE_EVENT.size):
            if len(header) != TRACE_EVENT.size:
                raise ValueError(f"{path}: truncated event header")
            op, frame, _, _, size = TRACE_EVENT.unpack(header)
            if not 1 <= op <= len(TRACE_OPS) or size > length - stream.tell():
                raise ValueError(f"{path}: invalid RGDSPICA event")
            name = TRACE_OPS[op - 1]
            if name == "start":
                if current_frame is not None or frame != counts["start"] + 1 or size:
                    raise ValueError(f"{path}: invalid frame start")
                current_frame = frame
            elif frame != current_frame or current_frame is None:
                raise ValueError(f"{path}: event outside its frame")
            elif name == "end":
                if size:
                    raise ValueError(f"{path}: invalid frame end")
                current_frame = None
            if name == "command_list" and size % 4:
                raise ValueError(f"{path}: unaligned PICA command words")
            counts[name] += 1
            payload[name] += size
            stream.seek(size, 1)
    if current_frame is not None:
        raise ValueError(f"{path}: missing frame end")
    return {
        "frames": counts["start"],
        "event_counts": dict(counts),
        "payload_bytes": dict(payload),
        "proven_drops": 0,
        "complete_access_trace": False,
        "reason": (
            "Command words and transfer registers omit initial GPU state, per-draw texture "
            "and attachment byte effects, and CPU memory activity. Preserve all work."
        ),
    }


def read_ranges(items: list[list[int]]) -> tuple[Span, ...]:
    return tuple(Span(*item) for item in items)


def plan_json(path: Path) -> dict:
    source = json.loads(path.read_text())
    if source.get("complete_access_trace") is not True:
        raise ValueError("Drop planning requires a complete access trace")
    events = []
    for item in source["events"]:
        event = dict(item)
        for field in ("reads", "writes", "overwrites"):
            if field in event:
                event[field] = read_ranges(event[field])
        events.append(Event(**event))
    live = read_ranges(source["live_out"]) if "live_out" in source else None
    decisions = analyze(events, read_ranges(source["state"]), live)
    return {
        "kept": sum(decision.keep for decision in decisions),
        "dropped": sum(not decision.keep for decision in decisions),
        "decisions": [
            {"event": event.name, "keep": decision.keep, "reason": decision.reason}
            for event, decision in zip(events, decisions)
        ],
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("plan", "audit-pica"))
    parser.add_argument("trace", type=Path)
    args = parser.parse_args()
    report = plan_json(args.trace) if args.mode == "plan" else pica_audit(args.trace)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
