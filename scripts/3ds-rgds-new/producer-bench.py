#!/usr/bin/env python3
"""Capture ARM11 draw-list producer diagnostics from the saved RGDS gameplay scenes."""

import argparse
import importlib.util
import json
import os
from pathlib import Path
import re
import subprocess


SCRIPTS = Path(__file__).resolve().parent
OUTPUT = SCRIPTS.parents[1] / 'output/rgds-3ds-independent'
CONTROL_TITLES = ('kart', 'famista', 'zelda')
LIVE_START = 'echo LIVE_START >"$session/trace_marker"'
LIVE_END = 'echo LIVE_END >"$session/trace_marker"'
SAMPLER = 'producer-pc'
MAP = 'producer.jit'
THREADS = 'producer-threads.log'
WRITES = 'producer-writes.bin'
NATIVE = 'native-cache.bin'
REPORT_LIMIT = 256 * 1024 * 1024


class Measurement:
    def __init__(self, original, work, pid, period_ns, sample, arm_delay_ms):
        self.original = original
        self.work = work
        self.pid = int(pid)
        self.period_ns = period_ns
        self.sample = sample
        self.arm_delay_ms = arm_delay_ms

    def read_text(self):
        command = self.original.read_text()
        assert command.count(LIVE_START) == command.count(LIVE_END) == 1
        before, start, end = [], [], []
        if self.sample:
            before.append(f'cat /proc/{self.pid}/maps >{self.work}/producer-maps-start')
            before.append(f'(status=0; {self.work}/{SAMPLER} {self.pid} 12000 {self.period_ns} '
                          f'>{self.work}/producer-pc.log 2>{self.work}/producer-pc.stderr || status=$?; '
                          f'echo "$status" >{self.work}/producer-pc.status) &')
            before.extend(('producer_sampler=$!', 'sleep .02'))
            end.extend((f'cat /proc/{self.pid}/maps >{self.work}/producer-maps-end',
                        'wait "$producer_sampler"'))
        if self.arm_delay_ms is not None:
            arm = f': >{self.work}/{WRITES}.arm'
            if self.arm_delay_ms:
                arm = f'(sleep {self.arm_delay_ms / 1000:.3f}; {arm}) &'
            start.append(arm)
        return command.replace(LIVE_START, '\n'.join([*before, LIVE_START, *start])).replace(
            LIVE_END, '\n'.join([LIVE_END, *end]))


def pull(bench, remote, local):
    size = bench.shell(f'test -f {bench.q(remote)} && wc -c <{bench.q(remote)}', check=False)
    if not size.isdecimal() or int(size) > REPORT_LIMIT:
        raise ValueError(f'Missing or oversized device capture {remote}')
    partial = local.with_suffix(local.suffix + '.partial')
    try:
        subprocess.run(bench.controls.adb + ['pull', remote, str(partial)], check=True, timeout=90)
        assert partial.stat().st_size == int(size), f'Truncated device capture {local}'
        partial.replace(local)
    finally:
        partial.unlink(missing_ok=True)


def save_json(path, value):
    path.write_text(json.dumps(value, indent=2) + '\n')


def record_title(cpu, bench, capture, title, environment, digest, args):
    record = bench.record
    measure = bench.controls.measure
    process_id = None
    trace_window = capture / 'zelda-repeat-01' if args.trace_on_repeat and title == 'zelda' else capture

    def inspect_process(pid):
        nonlocal process_id
        process_id = int(pid)

    def record_window(window, title, visibility_frames, fps_probe_mode):
        assert process_id is not None
        arm_delay_ms = args.trace_delay_ms if args.trace and window == trace_window else None
        bench.controls.measure = Measurement(measure, bench.work, process_id, args.period_ns,
                                             args.sampler is not None, arm_delay_ms)
        try:
            record(window, title, visibility_frames, fps_probe_mode)
        finally:
            bench.controls.measure = measure
        if args.sampler:
            for name in ('producer-pc.log', 'producer-pc.stderr', 'producer-pc.status',
                         'producer-maps-start', 'producer-maps-end'):
                pull(bench, f'{bench.work}/{name}', window / name)
            if (window / 'producer-pc.status').read_text().strip() != '0':
                raise RuntimeError((window / 'producer-pc.stderr').read_text().strip())

    bench.record = record_window
    try:
        cpu.record_title(bench, capture, title, environment, digest, args.zelda_repeats,
                         args.timing, inspect_process=inspect_process)
    finally:
        bench.record = record


def read_summary(cpu, native, probe, path, title):
    result = cpu.capture_summary(probe, path, title)
    original = json.loads((path / f'{title}-report.json').read_text())
    app = probe.ANSI_CSI.sub('', (path / f'{title}-app.log').read_text(errors='replace'))
    trace = (path / f'{title}-drm.log').read_text(errors='replace')
    game = original['game']
    edges = dict(vblanks=game['exact_sample_start_end_vblank'],
                 monotonic_us=game['exact_sample_start_end_us'])
    native.attach_telemetry(result, probe, app, edges)
    result['initial_input_30'] = cpu.first_held_interval(
        probe, app, trace, title, game['normal_vblank_hz'], required_vblanks=30)
    result['gpu'] = dict(counters=original['gpu'], load=original['drm']['gpu_load'])
    intervals = [(edges, result)]
    for initial in (result['initial_input'], result['initial_input_30']):
        if initial.get('available'):
            span = initial['guest_window']
            native.attach_telemetry(initial, probe, app, span)
            initial['audio'] = native.audio_window(app, span)
            intervals.append((span, initial))
    sampler = path / 'producer-pc.log'
    samples = []
    sample_span = None
    if sampler.is_file():
        sampler_log = sampler.read_text()
        samples = [int(stamp) for stamp in re.findall(r'(?m)^P (\d+) [0-9a-fA-F]+$', sampler_log)]
        header = re.search(r'(?m)^S (\d+) (\d+) (\d+)$', sampler_log)
        footer = re.search(r'(?m)^E (\d+) (\d+) (\d+)$', sampler_log)
        if header and footer:
            start, tid, period_ns = map(int, header.groups())
            stop, recorded, lost = map(int, footer.groups())
            assert len(samples) == recorded and stop > start, 'Inconsistent task-clock capture'
            sample_span = start, stop
            result['sampler'] = dict(monotonic_ns=sample_span, tid=tid, period_ns=period_ns,
                                     recorded=recorded, lost=lost)
    list_times = [int(stamp) for stamp in re.findall(r'(?m)^RGDS PRODUCER LIST (\d+) ', app)]
    for clock, detail in intervals:
        start, stop = (stamp * 1000 for stamp in clock['monotonic_us'])
        detail['pica_lists'] = sum(start <= stamp < stop for stamp in list_times)
        if sampler.is_file():
            detail['pc_samples'] = sum(start <= stamp < stop for stamp in samples)
            detail['pc_interval_fully_sampled'] = bool(sample_span and sample_span[0] <= start
                                                       and stop <= sample_span[1])
    return result


def summarize(cpu, native, destination, titles):
    probe = cpu.load_module('rgds_fps_probe', SCRIPTS / 'fps-probe-report.py')
    result = {}
    for title in titles:
        capture = destination / title
        if not (capture / f'{title}-report.json').is_file():
            continue
        run = result[title] = {'cold': read_summary(cpu, native, probe, capture, title)}
        run['warm'] = [read_summary(cpu, native, probe, item, title)
                       for item in sorted(capture.glob('zelda-repeat-*'))
                       if (item / f'{title}-report.json').is_file()]
        for name in ('candidate', 'cache-capture', 'cache-input'):
            metadata = capture / (name + '.json')
            if metadata.is_file():
                run[name.replace('-', '_')] = json.loads(metadata.read_text())
        complete = capture / f'{title}-complete-app.log'
        log = complete.read_text(errors='replace') if complete.is_file() else ''
        run['writer_capture'] = re.findall(r'(?m)^RGDS PRODUCER WRITES (?:BEGIN|END).+$', log)
        if len(run['writer_capture']) == 2:
            begin, end = [int(re.search(r'\bns=(\d+)', row)[1]) for row in run['writer_capture']]
            submitted = [int(stamp) for stamp in re.findall(r'(?m)^RGDS PRODUCER LIST (\d+) ', log)]
            run['writer_capture_pica_lists'] = sum(begin <= stamp < end for stamp in submitted)
    save_json(destination / 'summary.json', result)


def run_title(cpu, native, bench, capture, title, digest, args):
    bench.set_capture_paths(capture)
    fixture, expected = ((bench.game.fixture, bench.game.kart_hash) if title == 'kart' else
                         (bench.zelda_fixture, bench.base.fixture_hash))
    fixture_digest = native.digest_file(fixture)
    assert fixture_digest == expected, f'{title}: saved benchmark fixture changed'
    cache_dir = f'{bench.work}/native-cache-private'
    cache_path = f'{cache_dir}/{NATIVE}'
    environment = dict(PLUMOS_RGDS_NEW_RENDERER='1', RGDS_CPU_REGION='0',
                       RGDS_CPU_REGION_STATS='0', RGDS_PICA_WORKER='pin', RGDS_PICA_CPU='3',
                       RGDS_CPU_NATIVE_CACHE=args.cache_mode,
                       RGDS_CPU_NATIVE_CACHE_FAST=str(int(args.cache_fast)),
                       PLUMOS_RGDS_PRODUCER_LISTS=str(int(args.list_log)))
    if args.timing:
        environment.update(PLUMOS_RGDS_FPS_PROBE_MODE='baseline',
                           PLUMOS_RGDS_FPS_PROBE_ARM=f'{bench.work}/fps-probe-arm',
                           PLUMOS_RGDS_FPS_PROBE_TIMING='1', PLUMOS_RGDS_CPU_TIMING='1')
    if args.cache_mode != 'off':
        environment['RGDS_CPU_NATIVE_CACHE_PATH'] = cache_path
    if args.sampler:
        environment['PLUMOS_RGDS_PRODUCER_MAP'] = f'{bench.work}/{MAP}'
        if not args.list_log:
            environment['PLUMOS_RGDS_PRODUCER_THREADS'] = f'{bench.work}/{THREADS}'
    if args.trace:
        environment['PLUMOS_RGDS_PRODUCER_WRITES'] = f'{bench.work}/{WRITES}'
    duplicate = environment.keys() & args.extra_environment.keys()
    assert not duplicate, f'Harness-managed environment settings: {sorted(duplicate)}'
    environment.update(args.extra_environment)
    save_json(capture / 'candidate.json', dict(environment=environment, binary_sha256=digest,
              fixture_sha256=fixture_digest, fixture_slot=20 if title == 'kart' else 1,
              sampler_period_ns=args.period_ns if args.sampler else None,
              trace_delay_ms=args.trace_delay_ms if args.trace else None,
              trace_on_repeat=args.trace and args.trace_on_repeat and title == 'zelda'))
    if args.cache_mode == 'use':
        cache, cache_info = native.read_cache(args.cache_run / title, digest)
    assert bench.shell(f'test ! -e {bench.q(bench.work)} && echo clear', check=False) == 'clear', \
        'A previous benchmark scratch stage is still present'
    with bench.stage(capture, 30, environment, args.binary, isolated_data=True):
        slot = '0004000000030600.20.cst' if title == 'kart' else '00040000000EC200.01.cst'
        staged = bench.shell(f'sha256sum {bench.work}/states.*/{slot}').split()
        assert staged[0] == fixture_digest, f'{title}: device benchmark fixture changed'
        if args.cache_mode != 'off':
            bench.shell(f'mkdir -m 700 {bench.q(cache_dir)}')
        if args.cache_mode == 'use':
            native.push_cache(bench, capture, cache_path, cache, cache_info)
        if args.sampler:
            bench.push(args.sampler, f'{bench.work}/{SAMPLER}')
            bench.shell(f'chmod 700 {bench.work}/{SAMPLER}')
        bench.select_title(args.start_at, title)
        try:
            record_title(cpu, bench, capture, title, environment, digest, args)
            sample_outputs = ([MAP, THREADS] if not args.list_log else [MAP]) if args.sampler else []
            for name in sample_outputs + ([WRITES] if args.trace else []):
                pull(bench, f'{bench.work}/{name}', capture / name)
            if args.trace:
                log = (capture / f'{title}-complete-app.log').read_text(errors='replace')
                assert re.search(r'(?m)^RGDS PRODUCER WRITES END .*io_ok=1$', log), \
                    f'{title}: the writer trace did not finish successfully'
            if args.cache_mode == 'record':
                native.pull_cache(bench, capture, cache_path, digest)
            elif args.cache_mode == 'use':
                assert bench.game.digest(cache_path) == cache_info['sha256'], 'Cache playback altered input'
                log = (capture / f'{title}-complete-app.log').read_text(errors='replace')
                rows = list(native.telemetry(log, native.CACHE_TAG))
                assert any(row.get('loaded', 0) > 0 for row in rows), 'No native cache entries loaded'
                assert any(row.get('hits', 0) > 0 for row in rows), 'No cached native block executed'
        finally:
            if bench.game.get_pid():
                bench.restore_fe()
            bench.select_title(title, args.start_at)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--label', required=True)
    parser.add_argument('--serial', default=os.environ.get('ANDROID_SERIAL'),
                        help='ADB serial of the RGDS (defaults to ANDROID_SERIAL)')
    parser.add_argument('--binary', type=Path)
    parser.add_argument('--title', choices=('kart', 'zelda'), action='append')
    parser.add_argument('--start-at', choices=CONTROL_TITLES, default='kart')
    parser.add_argument('--zelda-repeats', type=int, choices=range(4), default=1)
    parser.add_argument('--sampler', type=Path, help='AArch64 producer-pc executable')
    parser.add_argument('--period-ns', type=int, default=2_000_000)
    parser.add_argument('--timing', action=argparse.BooleanOptionalAction, default=True)
    parser.add_argument('--list-log', action=argparse.BooleanOptionalAction, default=True,
                        help='disable producer log overhead for an unprofiled control run')
    parser.add_argument('--trace', action='store_true', help='record RAM writer attribution in the first window')
    parser.add_argument('--trace-delay-ms', type=int, default=0, metavar='MS',
                        help='offset writer capture from the start of inputs, up to 8000 ms')
    parser.add_argument('--trace-on-repeat', action='store_true',
                        help='arm on the first Zelda repeat instead of the cold window')
    parser.add_argument('--cache-mode', choices=('off', 'record', 'use'), default='off')
    parser.add_argument('--cache-fast', action='store_true', help='reuse the native cache with fast lookup')
    parser.add_argument('--cache-run', type=Path, help='record campaign from this exact binary')
    parser.add_argument('--env', action='append', default=[], metavar='NAME=VALUE')
    parser.add_argument('--report-only', action='store_true')
    args = parser.parse_args()
    if not re.fullmatch(r'[A-Za-z0-9_-]+', args.label):
        parser.error('label must contain only ASCII letters, digits, underscores, and dashes')
    titles = args.title or ('kart', 'zelda')
    if len(set(titles)) != len(titles):
        parser.error('each title can occur only once')
    destination = OUTPUT / args.label
    spec = importlib.util.spec_from_file_location('rgds_cpu_bench', SCRIPTS / 'cpu-bench.py')
    cpu = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(cpu)
    native = cpu.load_module('rgds_native_bench', SCRIPTS / 'cpu-native-bench.py')
    native.CACHE_FILENAME = NATIVE
    if args.report_only:
        summarize(cpu, native, destination, titles)
        return
    if not args.serial:
        parser.error('--serial or ANDROID_SERIAL is required for device benchmarks')
    if not args.binary or not args.binary.is_file():
        parser.error('--binary must point to the instrumented candidate build')
    if args.sampler and (not args.sampler.is_file() or not 100_000 <= args.period_ns <= 100_000_000):
        parser.error('sampler must exist and sample between 0.1 ms and 100 ms')
    if args.trace and (args.sampler or args.cache_mode != 'off'):
        parser.error('RAM writer tracing requires a separate launch with native cache and sampling off')
    if not args.list_log and args.trace:
        parser.error('producer list logging is required when tracing writers')
    if not 0 <= args.trace_delay_ms <= 8000 or (args.trace_delay_ms and not args.trace):
        parser.error('--trace-delay-ms must be between 0 and 8000 and requires --trace')
    if args.trace_on_repeat and (not args.trace or 'zelda' not in titles or not args.zelda_repeats):
        parser.error('--trace-on-repeat requires writer tracing and at least one Zelda repeat')
    if (args.cache_mode == 'use') != (args.cache_run is not None):
        parser.error('--cache-run is required for native cache playback')
    if args.cache_fast and args.cache_mode != 'use':
        parser.error('--cache-fast requires --cache-mode use')
    args.extra_environment = {}
    for setting in args.env:
        name, separator, value = setting.partition('=')
        if (not separator or not re.fullmatch(r'(?:PLUMOS_RGDS_|RGDS_CPU_)[A-Z0-9_]+', name)
                or name in args.extra_environment):
            parser.error(f'invalid or duplicate environment setting {name!r}')
        args.extra_environment[name] = value
    digest = native.digest_file(args.binary)
    bench = cpu.load_module('rgds_renderer_benchmark', OUTPUT / 'benchmark.py')
    if bench.controls.adb[1:] != ['-s', args.serial]:
        parser.error('the benchmark ADB configuration must select the specified RGDS with -s')
    destination.mkdir()
    bench.restore_fe()
    before = cpu.preservation(bench)
    save_json(destination / 'preserved-before.json', before)
    bench.shell('grep -qs " /sys/kernel/debug debugfs " /proc/mounts || mount -t debugfs debugfs /sys/kernel/debug')
    try:
        for title in titles:
            run_title(cpu, native, bench, destination / title, title, digest, args)
    finally:
        bench.restore_fe()
        assert bench.shell(f'test ! -e {bench.q(bench.work)} && echo clear', check=False) == 'clear', \
            'Benchmark scratch cleanup did not finish'
        after = cpu.preservation(bench)
        save_json(destination / 'preserved-after.json', after)
        summarize(cpu, native, destination, titles)
        assert after == before, 'Installed emulator, states, or ROM evidence changed'
        print(f'Original states, two ROM hashes, and {len(after["rom_paths"])} ROM paths verified.', flush=True)


if __name__ == '__main__':
    main()
