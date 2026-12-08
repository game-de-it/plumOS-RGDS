#!/usr/bin/env python3
"""Summarize GSP buffer swaps and transfer requests in one RGDS mono trace per launch."""

import argparse
from bisect import bisect_left
from collections import Counter
import json
from pathlib import Path
from typing import NamedTuple


class Swap(NamedTuple):
    vblank: int
    screen: int
    left: int
    right: int
    format: int


class Copy(NamedTuple):
    vblank: int
    source: int
    destination: int
    size: int
    is_texture: int


class Host(NamedTuple):
    vblank: int
    top_left: int
    top_right: int
    bottom: int


class Model(NamedTuple):
    value: int


def read_trace(path):
    record_types = {'SWAP': Swap, 'COPY': Copy, 'HOST': Host, 'MODEL': Model}
    records = {kind: [] for kind in record_types}
    with path.open(errors='replace') as stream:
        for number, line in enumerate(stream, start=1):
            _, separator, payload = line.partition('RGDS MONO ')
            if not separator:
                continue
            tokens = payload.split()
            if not tokens:
                raise ValueError(f'{path}:{number}: missing record type')
            kind, *fields = tokens
            if kind in record_types:
                try:
                    record = record_types[kind](*(int(field) for field in fields))
                except (TypeError, ValueError) as error:
                    raise ValueError(f'{path}:{number}: malformed {kind} record') from error
                records[kind].append(record)
    if not any(records[kind] for kind in ('SWAP', 'COPY', 'HOST')):
        raise ValueError(f'{path}: no RGDS MONO display records')
    return records


def framebuffer_starts(swaps):
    left, right, bottom = set(), set(), set()
    for swap in swaps:
        if swap.screen == 0:
            left.add(swap.left)
            right.add(swap.right)
        else:
            bottom.update((swap.left, swap.right))
    return left - {0}, right - {0}, bottom - {0}


def intersecting_starts(starts, transfer):
    low = bisect_left(starts, transfer.destination)
    high = bisect_left(starts, transfer.destination + transfer.size, lo=low)
    return starts[low:high]


def addresses(values):
    return [f'0x{value:08x}' for value in sorted(values)]


def summarize(path, records, start, end):
    def selected(kind):
        return [record for record in records[kind]
                if (start is None or start <= record.vblank) and
                (end is None or record.vblank < end)]

    swaps = selected('SWAP')
    copies = selected('COPY')
    hosts = selected('HOST')
    left, right, bottom = framebuffer_starts(records['SWAP'])
    protected = sorted(left | bottom)
    right = sorted(right)

    display = [copy for copy in copies if not copy.is_texture]
    measured = [copy for copy in display if copy.destination > 0 and copy.size > 0]
    matched_starts = set()
    right_only = []
    for copy in measured:
        candidates = intersecting_starts(right, copy)
        if candidates and not intersecting_starts(protected, copy):
            matched_starts.update(candidates)
            right_only.append(copy)

    destination_counts = Counter(copy.destination for copy in right_only)
    report = {
        'trace': str(path),
        'selection': {'start_vblank_inclusive': start, 'end_vblank_exclusive': end},
        'model_replies_in_entire_trace': dict(sorted(Counter(
            model.value for model in records['MODEL']).items())),
        'swaps': {
            'top': sum(swap.screen == 0 for swap in swaps),
            'bottom': sum(swap.screen == 1 for swap in swaps),
            'top_with_distinct_right': sum(
                swap.screen == 0 and swap.left > 0 and swap.right > 0 and
                swap.left != swap.right for swap in swaps),
        },
        'observed_framebuffer_starts_in_entire_trace': {
            'top_left': addresses(left),
            'top_right': addresses(right),
            'bottom': addresses(bottom),
            'matched_right_only': addresses(matched_starts),
        },
        'copies': {
            'texture_requests': len(copies) - len(display),
            'display_requests': len(display),
            'display_unknown_extent': len(display) - len(measured),
            'display_known_bytes': sum(copy.size for copy in measured),
            'right_only_display_requests': len(right_only),
            'right_only_display_bytes': sum(copy.size for copy in right_only),
            'right_only_requests_by_copy_destination': {
                f'0x{address:08x}': destination_counts[address]
                for address in sorted(destination_counts)
            },
        },
        'host_cumulative_presentations': {
            'samples': len(hosts),
            'first': hosts[0]._asdict() if hosts else None,
            'last': hosts[-1]._asdict() if hosts else None,
        },
    }
    return report, measured, sorted(matched_starts)


def main():
    parser = argparse.ArgumentParser(
        description=__doc__,
        epilog='Right-only classification describes observed framebuffer start addresses. '
               'It provides no proof of memory liveness.')
    parser.add_argument('trace', type=Path)
    parser.add_argument('--baseline', type=Path, help='comparison trace from a separate launch')
    parser.add_argument('--start-vblank', type=int, help='inclusive selection start')
    parser.add_argument('--end-vblank', type=int, help='exclusive selection end')
    args = parser.parse_args()
    if (args.start_vblank is not None and args.end_vblank is not None and
            args.start_vblank >= args.end_vblank):
        parser.error('the end VBlank must follow the start VBlank')

    try:
        report, measured, _ = summarize(
            args.trace, read_trace(args.trace), args.start_vblank, args.end_vblank)
        if args.baseline:
            baseline, _, baseline_right = summarize(
                args.baseline, read_trace(args.baseline), None, None)
            hits = [copy for copy in measured if intersecting_starts(baseline_right, copy)]
            report = {
                'profile': report,
                'baseline': baseline,
                'profile_copies_intersecting_baseline_right_only_starts': {
                    'display_requests': len(hits),
                    'display_bytes': sum(copy.size for copy in hits),
                },
            }
    except (OSError, ValueError) as error:
        parser.exit(2, f'{error}\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
