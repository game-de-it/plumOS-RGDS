#!/usr/bin/env python3
"""Compare the RGDS CPU paths with the same binary and isolated save data."""

import argparse
from collections import defaultdict
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time


ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / 'output/rgds-3ds-independent'
ROMS = (
    '/storage/user/Roms/3ds/Mario Kart 7 (Japan).cci',
    '/storage/user/Roms/3ds/The Legend of Zelda - A Link Between Worlds (Japan).cci',
)
SCENE_VBLANKS = {'kart': 60, 'zelda': 45}
MODE_SETTINGS = {'off': '0', 'on': '1'}
CPU_TIMING_TAG = 'RGDS CPU TIMING '
CPU_TIMING_FIELDS = (
    'guest_other_ns', 'jit_translate_ns', 'jit_emit_ns', 'jit_blocks',
    'svc_ns', 'svc_calls', 'timer_ns', 'timer_calls', 'scheduler_ns', 'scheduler_calls',
)
REGION_TAG = 'RGDS_CPU_REGION '
REGION_FIELDS = ('compiled', 'blocks', 'executed', 'fallback', 'guest_ticks')
OPTIONAL_REGION_FIELDS = ('stack_compiled', 'stack_executed', 'poll_iterations', 'poll_guest_ticks')
PROFILE_MAGIC = 'RGDS ARM11 REGION PROFILE 1'
PROFILE_MAX_ROWS = 4096
PROFILE_MAX_BYTES = len(PROFILE_MAGIC) + 1 + PROFILE_MAX_ROWS * 96
PROFILE_ROW = re.compile(r'([0-9a-f]{16}) ([0-9a-f]{8}) ([0-9a-f]{16}) ([0-9]{1,20})')
MANAGED_ENV = {
    'PLUMOS_RGDS_NEW_RENDERER', 'RGDS_CPU_REGION', 'RGDS_CPU_REGION_STATS',
    'PLUMOS_RGDS_FPS_PROBE_MODE', 'PLUMOS_RGDS_FPS_PROBE_ARM', 'PLUMOS_RGDS_FPS_PROBE_TIMING',
    'PLUMOS_RGDS_CPU_TIMING', 'RGDS_CPU_REGION_PROFILE', 'RGDS_CPU_REGION_PROFILE_PATH',
}


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


def preservation(bench):
    manifest = bench.shell('find /storage/user/Roms -type f | LC_ALL=C sort', timeout=20)
    rom_digests = bench.shell('sha256sum ' + ' '.join(map(bench.q, ROMS)), timeout=120)
    paths = manifest.splitlines()
    assert paths and all(rom in paths for rom in ROMS), 'The existing test ROMs must be present'
    assert len(rom_digests.splitlines()) == len(ROMS), 'Could not hash the test ROMs'
    return dict(installed=bench.verify_original_files(), rom_paths=paths, rom_sha256=rom_digests.splitlines())


def read_profile(path):
    if not path.is_file() or path.stat().st_size > PROFILE_MAX_BYTES:
        raise ValueError(f'Missing or oversized region profile {path}')
    contents = path.read_bytes()
    lines = contents.decode('ascii').splitlines()
    if not 1 < len(lines) <= PROFILE_MAX_ROWS + 1 or lines[0] != PROFILE_MAGIC:
        raise ValueError(f'Invalid region profile header or row count {path}')
    rows = lines[1:]
    locations = set()
    hits = 0
    for row in rows:
        match = PROFILE_ROW.fullmatch(row)
        if not match:
            raise ValueError(f'Malformed row in region profile {path}')
        location, end, _, count = match.groups()
        begin = int(location, 16) & 0xffffffff
        end = int(end, 16)
        count = int(count)
        if (location in locations or not 0 < end - begin <= 512 or begin >> 12 != (end - 1) >> 12
                or not 4 <= count <= 2**64 - 1):
            raise ValueError(f'Invalid row in region profile {path}')
        locations.add(location)
        hits += count
    return dict(rows=len(rows), recorded_hits=hits, sha256=hashlib.sha256(contents).hexdigest())


def collect_profile(bench, capture, title, remote):
    size = bench.shell(f'test -s {bench.q(remote)} && wc -c <{bench.q(remote)}', check=False)
    if not size:
        return
    if not size.isdecimal() or int(size) > PROFILE_MAX_BYTES:
        raise ValueError(f'{title}: device returned an invalid region profile size')
    local = capture / f'{title}-regions.txt'
    subprocess.run(bench.controls.adb + ['pull', remote, str(local)], check=True, timeout=20)
    assert local.stat().st_size == int(size)
    read_profile(local)


def record_title(bench, capture, title, environment, binary_digest, repeats, timing, inspect_process=None):
    initial_log = int(bench.shell(f'wc -l <{bench.log}'))
    pid = bench.game.launch(bench.labels[title])
    try:
        running = bench.shell(f'tr "\\000" "\\n" </proc/{pid}/environ').splitlines()
        assert all(f'{name}={value}' in running for name, value in environment.items())
        assert 'PLUMOS_AZAHAR_INTEGER_SCALING=1' in running
        assert 'PLUMOS_AZAHAR_LCD_30=1' in running
        assert bench.game.digest(f'/proc/{pid}/exe') == binary_digest
        is_kart = title == 'kart'
        bench.base.state(pid, False, 20 if is_kart else 1, -1 if is_kart else 0)
        if inspect_process is not None:
            inspect_process(pid)
        samples = repeats + 1 if title == 'zelda' else 1
        for attempt in range(samples):
            window = capture if attempt == 0 else capture / f'zelda-repeat-{attempt:02d}'
            bench.set_capture_paths(window)
            bench.game.check_atlas(f'{title}-start')
            arm_mode = 'baseline' if timing and attempt == 0 else None
            if is_kart:
                bench.check.touch(316, 176)
                time.sleep(.65)
                bench.check.events(3, (1, 304, 1))
            try:
                bench.record(window, title, 0, arm_mode)
            finally:
                if is_kart:
                    bench.check.events(3, (1, 304, 0))
            bench.game.check_atlas(f'{title}-end')
            bench.report(window, title, 30)
    finally:
        bench.set_capture_paths(capture)
        try:
            if bench.game.get_pid() == pid:
                bench.base.exit_menu(pid)
        finally:
            history = bench.shell(f'tail -n +{initial_log + 1} {bench.log}', timeout=30, check=False)
            (capture / f'{title}-complete-app.log').write_text(history + '\n')


def cpu_timing(probe, log, edges):
    if CPU_TIMING_TAG not in log:
        return None
    timing = probe.counter_window(log, CPU_TIMING_TAG, CPU_TIMING_FIELDS, edges,
                                  named_clock=('vblanks', 'wall_ns'))
    if timing['complete']:
        vblanks = edges['vblanks'][1] - edges['vblanks'][0]
        timing['wall_ms_per_vblank'] = {name.removesuffix('_ns'): round(value / (1_000_000 * vblanks), 3)
                                        for name, value in timing['counts'].items() if name.endswith('_ns')}
    return timing


def region_stats(log, edges):
    samples = defaultdict(list)
    start, end = edges['monotonic_us']
    for line in log.splitlines():
        if not line.startswith(REGION_TAG):
            continue
        row = dict(item.split('=', 1) for item in line[len(REGION_TAG):].split())
        elapsed = int(row['ts_ns']) // 1_000
        if start <= elapsed <= end:
            samples[row['cpu'], row['space']].append((elapsed, row))
    result = []
    for (cpu, space), rows in samples.items():
        if len(rows) < 2:
            continue
        (start_us, first), (end_us, last) = rows[0], rows[-1]
        fields = REGION_FIELDS + tuple(key for key in OPTIONAL_REGION_FIELDS if key in first and key in last)
        counts = {key: int(last[key]) - int(first[key]) for key in fields}
        if end_us <= start_us or any(value < 0 for value in counts.values()):
            continue
        result.append(dict(cpu=int(cpu), address_space=space, enabled=last['enabled'] == '1',
                           samples=len(rows), sampled_edge_offsets_ms=[round((start_us - start) / 1_000, 3),
                                                                       round((end - end_us) / 1_000, 3)],
                           counts=counts))
    return result


def first_held_interval(probe, app, trace, title, normal_hz, required_vblanks=None):
    marker = probe.LIVE_START_TAG.search(trace)
    if marker is None:
        return {'available': False, 'reason': 'Missing input start marker'}
    start_us = round(float(marker[1]) * 1_000_000)
    frames = [tuple(map(int, row)) for row in probe.FRAME_TAG.findall(app)]
    present = {frame[1]: frame for frame in frames if frame[0] >= start_us}
    required = SCENE_VBLANKS[title] if required_vblanks is None else required_vblanks
    if not present or min(present) + required not in present:
        return {'available': False, 'reason': 'Missing guest VBlank endpoints'}
    first, last = present[min(present)], present[min(present) + required]
    if last[0] <= first[0]:
        return {'available': False, 'reason': 'Guest clock is nonmonotonic'}
    elapsed = (last[0] - first[0]) / 1_000_000
    edges = dict(vblanks=[first[1], last[1]], monotonic_us=[first[0], last[0]])
    flips = {'upper': 0, 'lower': 0}
    for stamp, crtc in probe.FLIP_TAG.findall(trace):
        if first[0] <= round(float(stamp) * 1_000_000) < last[0]:
            flips['upper' if crtc == '1' else 'lower'] += 1
    return dict(available=True, guest_window=edges, wall_ms=round(elapsed * 1_000, 3),
                guest_vblank_hz=round(required / elapsed, 3),
                game_speed_percent=round(100 * required / (elapsed * normal_hz), 3),
                upper_lcd_hz=round(flips['upper'] / elapsed, 3),
                lower_lcd_hz=round(flips['lower'] / elapsed, 3),
                pica_draws_per_vblank=round((last[4] - first[4]) / required, 3),
                within_input_hold=title == 'kart' or last[0] <= start_us + probe.ZELDA_FIRST_MOVE_US,
                emulator_timing=probe.timing_stats(app, edges), cpu_timing=cpu_timing(probe, app, edges),
                region_stats=region_stats(app, edges))


def capture_summary(probe, capture, title):
    original = json.loads((capture / f'{title}-report.json').read_text())
    count = original['game']
    clock = original['drm']['lcd']
    app = probe.ANSI_CSI.sub('', (capture / f'{title}-app.log').read_text(errors='replace'))
    trace = (capture / f'{title}-drm.log').read_text(errors='replace')
    complete_app = capture / f'{title}-complete-app.log'
    profile_log = (re.findall(r'(?m)^RGDS CPU PROFILE (.+)$', probe.ANSI_CSI.sub(
        '', complete_app.read_text(errors='replace'))) if complete_app.is_file() else [])
    profile = dict(messages=profile_log)
    for name in ('regions', 'regions-input'):
        profile_file = capture / f'{title}-{name}.txt'
        if profile_file.is_file():
            profile[name] = read_profile(profile_file)
    edges = dict(vblanks=count['exact_sample_start_end_vblank'],
                 monotonic_us=count['exact_sample_start_end_us'])
    return dict(internal_resolution=original['internal_resolution'], gpu_driver=original['gpu_driver'],
                game_speed_percent=count['game_speed_pct'], guest_vblank_hz=count['guest_vblank_hz'],
                upper_lcd_hz=clock['upper']['fps'], lower_lcd_hz=clock['lower']['fps'],
                lcd_frame_gaps_ms={side: clock[side].get('frame_gap') for side in ('upper', 'lower')},
                audio=original['audio'], screens=original['screens'],
                pica_draws=count['pica_draws'], omitted_draws=count['omitted_draws'],
                emulator_timing=probe.timing_stats(app, edges),
                cpu_timing=cpu_timing(probe, app, edges), region_stats=region_stats(app, edges),
                region_profile=profile,
                initial_input=first_held_interval(probe, app, trace, title, count['normal_vblank_hz']))


def summarize(destination, titles, repeats):
    probe = load_module('rgds_fps_probe', Path(__file__).with_name('fps-probe-report.py'))
    results = {}
    for name in MODE_SETTINGS:
        capture = destination / name
        runs = results[name] = {}
        for title in titles:
            if (capture / f'{title}-report.json').is_file():
                runs[title] = capture_summary(probe, capture, title)
        runs['zelda_repeats'] = [capture_summary(probe, path, 'zelda')
                                 for number in range(1, repeats + 1)
                                 if (path := capture / f'zelda-repeat-{number:02d}').is_dir()
                                 and (path / 'zelda-report.json').is_file()]
    (destination / 'summary.json').write_text(json.dumps(results, indent=2) + '\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path)
    parser.add_argument('--label', required=True)
    parser.add_argument('--title', choices=SCENE_VBLANKS, action='append')
    parser.add_argument('--start-at', choices=(*SCENE_VBLANKS, 'famista'), default='kart')
    parser.add_argument('--mode', choices=MODE_SETTINGS, action='append')
    parser.add_argument('--zelda-repeats', type=int, choices=range(7), default=2)
    parser.add_argument('--timing', action='store_true', help='enable detailed CPU and FPS instrumentation')
    parser.add_argument('--region-stats', action=argparse.BooleanOptionalAction,
                        help='control region counters independently of timing; defaults to timing choice')
    profiles = parser.add_mutually_exclusive_group()
    profiles.add_argument('--record-profile', action='store_true', help='collect separate profiles in enabled mode')
    profiles.add_argument('--use-profiles', type=Path, metavar='DIR', help='read per-title profiles in enabled mode')
    parser.add_argument('--env', action='append', default=[], metavar='NAME=VALUE')
    parser.add_argument('--report-only', action='store_true')
    args = parser.parse_args()
    if not re.fullmatch(r'[A-Za-z0-9_-]+', args.label):
        parser.error('label must contain only ASCII letters, digits, underscores, and dashes')
    destination = OUTPUT / args.label
    titles = args.title or tuple(SCENE_VBLANKS)
    if args.report_only:
        summarize(destination, titles, args.zelda_repeats)
        return
    if not args.binary or not args.binary.is_file():
        parser.error('--binary must point to the CPU test build')
    if args.mode and len(set(args.mode)) != len(args.mode):
        parser.error('each mode can occur only once')
    if (args.record_profile or args.use_profiles) and args.mode and 'on' not in args.mode:
        parser.error('profile mode needs an enabled CPU run')
    if args.use_profiles:
        for title in titles:
            read_profile(args.use_profiles / f'{title}-regions.txt')
    extra_environment = {}
    for setting in args.env:
        name, separator, value = setting.partition('=')
        if (not separator or not re.fullmatch(r'(?:PLUMOS_RGDS_|RGDS_CPU_)[A-Z0-9_]+', name)
                or name in MANAGED_ENV or name in extra_environment):
            parser.error(f'invalid, duplicate, or harness-managed environment setting {name!r}')
        extra_environment[name] = value
    stats = args.timing if args.region_stats is None else args.region_stats
    destination.mkdir()
    binary_digest = hashlib.sha256(args.binary.read_bytes()).hexdigest()
    bench = load_module('rgds_renderer_benchmark', OUTPUT / 'benchmark.py')
    bench.restore_fe()
    before = preservation(bench)
    (destination / 'preserved-before.json').write_text(json.dumps(before, indent=2) + '\n')
    bench.shell('grep -qs " /sys/kernel/debug debugfs " /proc/mounts || mount -t debugfs debugfs /sys/kernel/debug')
    try:
        for mode in args.mode or MODE_SETTINGS:
            environment = dict(extra_environment, PLUMOS_RGDS_NEW_RENDERER='1',
                               RGDS_CPU_REGION=MODE_SETTINGS[mode], RGDS_CPU_REGION_STATS=str(int(stats)))
            if args.timing:
                environment.update(PLUMOS_RGDS_FPS_PROBE_MODE='baseline',
                                   PLUMOS_RGDS_FPS_PROBE_ARM=f'{bench.work}/fps-probe-arm',
                                   PLUMOS_RGDS_FPS_PROBE_TIMING='1', PLUMOS_RGDS_CPU_TIMING='1')
            remote_profile = f'{bench.work}/region-profile.txt'
            if mode == 'on' and (args.record_profile or args.use_profiles):
                environment.update(RGDS_CPU_REGION_PROFILE='record' if args.record_profile else 'use',
                                   RGDS_CPU_REGION_PROFILE_PATH=remote_profile)
            capture = destination / mode
            bench.set_capture_paths(capture)
            (capture / 'candidate.json').write_text(json.dumps(
                dict(environment=environment, binary_sha256=binary_digest), indent=2) + '\n')
            with bench.stage(capture, 30, environment, args.binary, isolated_data=True):
                selected = args.start_at
                try:
                    for title in titles:
                        bench.select_title(selected, title)
                        selected = title
                        if 'RGDS_CPU_REGION_PROFILE' in environment:
                            bench.shell(f'rm -f {bench.q(remote_profile)}')
                            if args.use_profiles:
                                profile = capture / f'{title}-regions-input.txt'
                                shutil.copyfile(args.use_profiles / f'{title}-regions.txt', profile)
                                bench.push(profile, remote_profile)
                        record_title(bench, capture, title, environment, binary_digest,
                                     args.zelda_repeats, args.timing)
                        if 'RGDS_CPU_REGION_PROFILE' in environment and args.record_profile:
                            collect_profile(bench, capture, title, remote_profile)
                finally:
                    if bench.game.get_pid():
                        bench.restore_fe()
                    bench.select_title(selected, args.start_at)
    finally:
        bench.restore_fe()
        after = preservation(bench)
        (destination / 'preserved-after.json').write_text(json.dumps(after, indent=2) + '\n')
        assert after == before, 'Installed executable, saves, or ROM evidence changed'
        print(f'test35 restored; verified original states, two ROM hashes, and {len(after["rom_paths"])} ROM paths.',
              flush=True)
        summarize(destination, titles, args.zelda_repeats)


if __name__ == '__main__':
    main()
