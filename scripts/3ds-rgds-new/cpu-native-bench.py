#!/usr/bin/env python3
"""Measure native ARM64 cache reuse and PICA offloading over the same Zelda scene."""

import argparse
from collections import defaultdict
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import sys


SCRIPTS = Path(__file__).resolve().parent
OUTPUT = SCRIPTS.parents[1] / 'output/rgds-3ds-independent'
MODES = ('record', 'baseline', 'native', 'pica', 'both')
CACHE_MODES = {'native', 'native-fast', 'both'}
WORKER_MODES = {'pica', 'both'}
CACHE_LIMIT = 64 * 1024 * 1024
CACHE_FILENAME = 'zelda-native-cache.bin'
CACHE_TAG = 'RGDS CPU NATIVE CACHE '
NATIVE_TIMING_TAG = 'RGDS CPU NATIVE TIMING '
PICA_TAG = 'RGDS_PICA_WORKER '
ANSI_CSI = re.compile(r'\x1b\[[0-?]*[ -/]*[@-~]')


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


def save_json(path, value):
    path.write_text(json.dumps(value, indent=2) + '\n')


def digest_file(path):
    digest = hashlib.sha256()
    with path.open('rb') as data:
        for chunk in iter(lambda: data.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def read_cache(capture, binary_digest):
    cache = capture / CACHE_FILENAME
    info = json.loads((capture / 'cache-capture.json').read_text())
    if (not cache.is_file() or cache.is_symlink() or not 0 < cache.stat().st_size <= CACHE_LIMIT
            or info['binary_sha256'] != binary_digest or info['bytes'] != cache.stat().st_size
            or info['sha256'] != digest_file(cache)):
        raise ValueError(f'Cache provenance or contents changed: {cache}')
    return cache, info


def pull_cache(bench, capture, remote, binary_digest):
    size = bench.shell(f'test -s {bench.q(remote)} && wc -c <{bench.q(remote)}', check=False).strip()
    if not size.isdecimal() or not 0 < int(size) <= CACHE_LIMIT:
        raise AssertionError('Native cache did not produce a bounded file on clean exit')
    temporary = capture / f'{CACHE_FILENAME}.partial'
    try:
        subprocess.run(bench.controls.adb + ['pull', remote, str(temporary)], check=True, timeout=90)
        temporary.chmod(0o600)
        digest = digest_file(temporary)
        assert temporary.stat().st_size == int(size) and digest == bench.game.digest(remote)
        temporary.replace(capture / CACHE_FILENAME)
        save_json(capture / 'cache-capture.json', {'binary_sha256': binary_digest,
                  'sha256': digest, 'bytes': int(size)})
    finally:
        temporary.unlink(missing_ok=True)


def push_cache(bench, capture, remote, cache, info):
    bench.push(cache, remote)
    bench.shell(f'chmod 600 {bench.q(remote)}')
    assert bench.game.digest(remote) == info['sha256'], 'Staged cache data differs'
    save_json(capture / 'cache-input.json', info)


def telemetry(log, tag):
    for line in ANSI_CSI.sub('', log).splitlines():
        if line.startswith(tag):
            fields = re.findall(r'([A-Za-z_][A-Za-z0-9_]*)=([^\s]+)', line[len(tag):])
            yield {key: int(value) if re.fullmatch(r'-?[0-9]+', value) else value
                   for key, value in fields}


def telemetry_window(log, tag, edges, fields):
    start, stop = edges['monotonic_us']
    vblank_start, vblank_stop = edges['vblanks']
    groups = defaultdict(list)
    for row in telemetry(log, tag):
        if not any(key in row for key in fields):
            continue
        stamp = row.get('ts_ns')
        vblank = row.get('vblank')
        if isinstance(stamp, int):
            stamp //= 1000
            if not start <= stamp <= stop:
                continue
        elif not isinstance(vblank, int) or not vblank_start <= vblank <= vblank_stop:
            continue
        key = row.get('mode'), row.get('cpu'), row.get('space')
        groups[key].append((stamp, vblank, row))
    samples = []
    for rows in groups.values():
        if len(rows) < 2:
            continue
        (first_us, first_vblank, first), (last_us, last_vblank, last) = rows[0], rows[-1]
        cumulative = {field: last[field] - first[field] for field in fields
                      if isinstance(first.get(field), int) and isinstance(last.get(field), int)}
        if any(value < 0 for value in cumulative.values()):
            continue
        edge_offsets = None if first_us is None or last_us is None else [
            round((first_us - start) / 1000, 3), round((stop - last_us) / 1000, 3)]
        samples.append(dict(counters=cumulative, samples=len(rows), sampled_edge_offsets_ms=edge_offsets,
                            sampled_vblanks=[first_vblank, last_vblank], first=first, last=last))
    return samples


def audio_window(log, edges):
    start, stop = edges['monotonic_us']
    pattern = r'(?m)^RGDS NEW AUDIO (\d+) (\d+) (\d+)\s*$'
    rows = [tuple(map(int, match)) for match in re.findall(pattern, log)]
    complete = [(held, requested) for previous, (time, held, requested) in zip(rows, rows[1:])
                if start <= previous[0] < time <= stop]
    total_held = sum(held for held, _ in complete)
    total_requested = sum(requested for _, requested in complete)
    return dict(complete_windows=len(complete), held_pcm_frames=total_held,
                requested_pcm_frames=total_requested,
                held_percent=round(100 * total_held / total_requested, 3) if total_requested else None)


NATIVE_COUNTERS = ('hits', 'misses', 'invalid', 'bytes', 'link_ns', 'lookup_ns')
NATIVE_TIMING_FIELDS = ('lookup_ns', 'lookup_calls', 'relink_ns', 'relink_calls', 'guest_run_ns')
PICA_COUNTERS = ('jobs', 'direct_jobs', 'cpu_ns', 'wall_ns', 'wait_ns', 'same_cpu_jobs',
                 'irq_calls', 'irq_ns', 'overlap_ns', 'owner_work_ns', 'prepared_lists',
                 'prepared_commands')


def attach_telemetry(summary, probe, log, edges):
    summary['native_cache'] = telemetry_window(log, CACHE_TAG, edges, NATIVE_COUNTERS)
    summary['pica_worker'] = telemetry_window(log, PICA_TAG, edges, PICA_COUNTERS)
    observed_hits = sum(sample['counters'].get('hits', 0) for sample in summary['native_cache'])
    observed_misses = sum(sample['counters'].get('misses', 0) for sample in summary['native_cache'])
    attempts = observed_hits + observed_misses
    summary['native_cache_sample_hit_pct'] = round(100 * observed_hits / attempts, 3) if attempts else None
    if NATIVE_TIMING_TAG in log:
        timing = probe.counter_window(log, NATIVE_TIMING_TAG, NATIVE_TIMING_FIELDS, edges,
                                      named_clock=('vblanks', 'wall_ns'))
        if timing['complete']:
            vblanks = edges['vblanks'][1] - edges['vblanks'][0]
            timing['wall_ms_per_vblank'] = {
                name.removesuffix('_ns'): round(value / (1_000_000 * vblanks), 3)
                for name, value in timing['counts'].items() if name.endswith('_ns')
            }
        summary['native_cpu_timing'] = timing


def capture_summary(cpu, probe, capture):
    summary = cpu.capture_summary(probe, capture, 'zelda')
    measured = json.loads((capture / 'zelda-report.json').read_text())
    counters = measured['game']
    edges = dict(vblanks=counters['exact_sample_start_end_vblank'],
                 monotonic_us=counters['exact_sample_start_end_us'])
    log = probe.ANSI_CSI.sub('', (capture / 'zelda-app.log').read_text(errors='replace'))
    attach_telemetry(summary, probe, log, edges)
    summary['frame_capture'] = {'gpu_load': measured['drm']['gpu_load'],
                                'threads': measured['drm']['threads']}
    trace = (capture / 'zelda-drm.log').read_text(errors='replace')
    summary['initial_input_30'] = cpu.first_held_interval(
        probe, log, trace, 'zelda', counters['normal_vblank_hz'], required_vblanks=30)
    for first in (summary['initial_input'], summary['initial_input_30']):
        if first.get('available'):
            attach_telemetry(first, probe, log, first['guest_window'])
            first['audio'] = audio_window(log, first['guest_window'])
    return summary


def summarize(cpu, destination):
    probe = load_module('rgds_fps_probe', SCRIPTS / 'fps-probe-report.py')
    result = {}
    for mode in (*MODES, 'native-fast'):
        capture = destination / mode
        if not (capture / 'zelda-report.json').is_file():
            continue
        full = probe.ANSI_CSI.sub('', (capture / 'zelda-complete-app.log').read_text(errors='replace'))
        native = list(telemetry(full, CACHE_TAG))
        worker = list(telemetry(full, PICA_TAG))
        result[mode] = dict(cold=capture_summary(cpu, probe, capture),
                            warm=[capture_summary(cpu, probe, repeat)
                                  for repeat in sorted(capture.glob('zelda-repeat-*'))
                                  if (repeat / 'zelda-report.json').is_file()],
                            native_cache_events=native,
                            pica_worker_tail=worker[-4:])
        for name in ('candidate', 'affinity', 'cache-capture', 'cache-input'):
            metadata = capture / f'{name}.json'
            if metadata.is_file():
                result[mode][name.replace('-', '_')] = json.loads(metadata.read_text())
    save_json(destination / 'summary.json', result)
    return result


def validate_mode(mode, capture, stats):
    log = (capture / 'zelda-complete-app.log').read_text(errors='replace')
    if mode in CACHE_MODES:
        native = list(telemetry(log, CACHE_TAG))
        assert any(row.get('loaded', 0) > 0 for row in native), 'No cache entries loaded in replay'
        assert any(row.get('hits', 0) > 0 for row in native), 'No cached native block executed'
    if mode in WORKER_MODES and stats:
        worker = list(telemetry(log, PICA_TAG))
        assert any(row.get('jobs', 0) > 0 and row.get('worker_cpu', -1) >= 0 for row in worker), \
            'No PICA worker processing recorded'


def capture_affinity(bench, capture, pid, worker_expected, worker_cpu):
    records = bench.shell(f'''awk '
        $1 == "Name:" {{name = $2}}
        $1 == "Pid:" {{tid = $2}}
        $1 == "Cpus_allowed_list:" {{print tid, name, $2}}
    ' /proc/{int(pid)}/task/*/status''')
    threads = [{'tid': int(tid), 'name': name, 'allowed_cpus': allowed_cpus}
               for tid, name, allowed_cpus in (line.split() for line in records.splitlines())]
    workers = [thread for thread in threads if thread['name'] == 'RGDS-PICA']
    save_json(capture / 'affinity.json', {'process_id': int(pid), 'threads': threads})
    if worker_expected:
        assert len(workers) == 1, 'Expected exactly one PICA worker'
        pinned = workers[0]['allowed_cpus']
        assert pinned.isdecimal() and (worker_cpu is None or pinned == str(worker_cpu)), \
            f'PICA worker has an unexpected CPU mask: {pinned}'
    else:
        assert not workers, 'Control run created a PICA worker'


def run_mode(cpu, bench, capture, mode, args, binary_digest, record_path):
    control = 'pin' if args.pin_control else 'off'
    environment = dict(PLUMOS_RGDS_NEW_RENDERER='1', RGDS_CPU_REGION='0', RGDS_CPU_REGION_STATS='0',
                       RGDS_PICA_WORKER=args.worker_mode if mode in WORKER_MODES else control,
                       RGDS_PICA_WORKER_STATS=str(int(args.stats)),
                       RGDS_CPU_NATIVE_CACHE_FAST='1' if mode == 'native-fast' else '0')
    environment.update(args.extra_environment)
    if args.worker_cpu is not None:
        environment['RGDS_PICA_CPU'] = str(args.worker_cpu)
    if args.timing:
        environment.update(PLUMOS_RGDS_FPS_PROBE_MODE='baseline',
                           PLUMOS_RGDS_FPS_PROBE_ARM=f'{bench.work}/fps-probe-arm',
                           PLUMOS_RGDS_FPS_PROBE_TIMING='1', PLUMOS_RGDS_CPU_TIMING='1')
    if args.split_timing:
        environment['PLUMOS_RGDS_CPU_NATIVE_TIMING'] = '1'

    cache_dir = f'{bench.work}/native-cache-private'
    remote = f'{cache_dir}/native-cache'
    if mode == 'record' or mode in CACHE_MODES:
        environment.update(RGDS_CPU_NATIVE_CACHE='record' if mode == 'record' else 'use',
                           RGDS_CPU_NATIVE_CACHE_PATH=remote)
    else:
        environment['RGDS_CPU_NATIVE_CACHE'] = 'off'

    bench.set_capture_paths(capture)
    fixture_digest = digest_file(bench.zelda_fixture)
    assert fixture_digest == bench.base.fixture_hash, 'The Zelda test fixture changed'
    save_json(capture / 'candidate.json', {'mode': mode, 'environment': environment,
              'binary_sha256': binary_digest, 'fixture_sha256': fixture_digest})
    assert bench.shell(f'test ! -e {bench.q(bench.work)} && echo clear', check=False) == 'clear', \
        'A previous scratch stage is still present'
    with bench.stage(capture, 30, environment, args.binary, isolated_data=True):
        if mode == 'record' or mode in CACHE_MODES:
            bench.shell(f'mkdir -m 700 {bench.q(cache_dir)}')
        if mode in CACHE_MODES:
            cache, info = read_cache(record_path, binary_digest)
            push_cache(bench, capture, remote, cache, info)
        bench.select_title(args.start_at, 'zelda')
        try:
            def inspect_process(pid):
                capture_affinity(bench, capture, pid, mode in WORKER_MODES, args.worker_cpu)

            cpu.record_title(bench, capture, 'zelda', environment, binary_digest,
                             args.zelda_repeats, args.timing, inspect_process=inspect_process)
            if mode == 'record':
                pull_cache(bench, capture, remote, binary_digest)
            elif mode in CACHE_MODES:
                assert bench.game.digest(remote) == info['sha256'], 'Playback modified its input cache'
            validate_mode(mode, capture, args.stats)
        finally:
            if bench.game.get_pid():
                bench.restore_fe()
            bench.select_title('zelda', args.start_at)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--label', required=True)
    cli.add_argument('--binary', type=Path)
    cli.add_argument('--mode', choices=(*MODES, 'native-fast'), action='append', help='ordered process runs')
    cli.add_argument('--cache-run', type=Path, help='prior record directory from this exact binary')
    cli.add_argument('--start-at', choices=('kart', 'zelda', 'famista'), default='kart')
    cli.add_argument('--zelda-repeats', type=int, choices=range(4), default=1)
    cli.add_argument('--worker-mode', choices=('sync', 'prep'), default='sync')
    cli.add_argument('--worker-cpu', type=int, choices=range(4))
    cli.add_argument('--pin-control', action=argparse.BooleanOptionalAction, default=True,
                     help='use the same emulation affinity for synchronous worker and control runs')
    cli.add_argument('--timing', action=argparse.BooleanOptionalAction, default=True)
    cli.add_argument('--split-timing', action='store_true', help='measure exact native lookup and relinking scopes')
    cli.add_argument('--stats', action=argparse.BooleanOptionalAction, default=True)
    cli.add_argument('--env', action='append', default=[], metavar='NAME=VALUE')
    cli.add_argument('--report-only', action='store_true')
    args = cli.parse_args()
    if not re.fullmatch(r'[A-Za-z0-9_-]+', args.label):
        cli.error('label must contain only ASCII letters, digits, underscores and dashes')
    destination = OUTPUT / args.label
    cpu = load_module('rgds_cpu_benchmark', SCRIPTS / 'cpu-bench.py')
    if args.report_only:
        summarize(cpu, destination)
        return
    if not args.binary or not args.binary.is_file():
        cli.error('--binary must refer to the test build')
    if args.split_timing and not args.timing:
        cli.error('--split-timing requires --timing')
    args.extra_environment = {}
    managed = {'RGDS_CPU_REGION', 'RGDS_CPU_REGION_STATS', 'RGDS_CPU_NATIVE_CACHE',
               'RGDS_CPU_NATIVE_CACHE_PATH', 'RGDS_CPU_NATIVE_CACHE_FAST', 'PLUMOS_RGDS_CPU_NATIVE_TIMING'}
    for setting in args.env:
        name, separator, value = setting.partition('=')
        if (not separator or not re.fullmatch(r'RGDS_CPU_[A-Z0-9_]+', name)
                or name in managed or name in args.extra_environment):
            cli.error(f'invalid, duplicate, or harness-managed environment setting {name!r}')
        args.extra_environment[name] = value
    modes = args.mode or MODES
    if len(set(modes)) != len(modes):
        cli.error('each mode can occur only once in a result directory')
    if args.cache_run and 'record' in modes:
        cli.error('choose either --cache-run or the record mode')
    if not args.cache_run and any(mode in CACHE_MODES for mode in modes):
        if 'record' not in modes or modes.index('record') > min(modes.index(mode) for mode in modes
                                                              if mode in CACHE_MODES):
            cli.error('run record first or supply --cache-run')

    binary_digest = digest_file(args.binary)
    record_path = args.cache_run or destination / 'record'
    if args.cache_run:
        read_cache(record_path, binary_digest)
    destination.mkdir(mode=0o700)
    save_json(destination / 'run-order.json', {'modes': modes, 'binary_sha256': binary_digest,
              'timing': args.timing, 'split_timing': args.split_timing, 'stats': args.stats,
              'repeats': args.zelda_repeats, 'extra_environment': args.extra_environment})
    bench = load_module('rgds_renderer_benchmark', OUTPUT / 'benchmark.py')
    bench.restore_fe()
    before = cpu.preservation(bench)
    save_json(destination / 'preserved-before.json', before)
    bench.shell('grep -qs " /sys/kernel/debug debugfs " /proc/mounts || mount -t debugfs debugfs /sys/kernel/debug')
    try:
        for mode in modes:
            print(f'Starting {mode} on the same Zelda fixture.', flush=True)
            run_mode(cpu, bench, destination / mode, mode, args, binary_digest, record_path)
    finally:
        bench.restore_fe()
        after = cpu.preservation(bench)
        save_json(destination / 'preserved-after.json', after)
        assert before == after, 'The installed executable, original states or ROM evidence changed'
        print(f'test35 restored and {len(after["rom_paths"])} ROM paths, two ROM hashes and both states verified.',
              flush=True)
        summarize(cpu, destination)


if __name__ == '__main__':
    main()
