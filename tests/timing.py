#!/usr/bin/env python3
"""Measure the linked PAL game on a copy of the D64 with deterministic inputs.

Each scenario starts at a chosen house and difficulty. Continue long sessions
by replenishing lives at respawn. The walkthrough is the unmodified game test.
"""

import argparse
import hashlib
import json
import random
import re
import shutil
import statistics
import tempfile
from pathlib import Path

from machine import ROOT, Symbols, await_ready, load_from_title, vice_session

FRAME_CYCLES = 312 * 63
# House, zero-based round, frames, seed, FIRE probability. A sixth value
# selects a fixed number of frames between presses instead.
CASES = (
    (1, 14, 6000, 32152, 0.36),
    (2, 12, 6000, 3541, 0.08),
    (3, 8, 6000, 95159, 0.31),
)
EXTENDED = (
    (3, 5, 4000, 6021, 0.22),
    (3, 254, 4000, 15710, 0.14),
    (3, 14, 6000, 32152, 0.36),
    (2, 14, 6000, 32152, 0.36),
    (3, 12, 6000, 3541, 0.08),
    (3, 10, 6500, 17243, 0.19),
    (1, 255, 8000, 671568, 0.42),
    (1, 10, 6500, 17243, 0.19),
    (1, 13, 6000, 527329, 0.27),
    (2, 30, 5000, 733769, 0.33),  # Simultaneous wolf re-entry and three shots.
    (3, 9, 6200, 880331, 0.22),
    (3, 42, 5800, 167105, 0.50),  # Three path decisions near the roof.
    (1, 64, 7000, 771233, 0.50),
    (2, 30, 6000, 512563, 0, 4),  # Two vertical shots as three wolves move and the player dies.
    (3, 254, 6000, 498322, 0, 2),  # Fast turns with FIRE on every other frame.
)
COUNTERS = (
    'coincident_bats',
    'perch_shots',
    'one_plane_frames',
    'two_plane_frames',
    'joined_shots',
    'shortened_shots',
    'deferred_actors',
    'shots_fired',
    'enemy_hits',
    'player_contacts',
)


def joystick(frames, seed, fire, period=0):
    rng = random.Random(seed)
    held = 0
    limits = (1, 16) if period == 2 else (3, 42) if period else (3, 53)
    for frame in range(frames):
        if not held:
            held = rng.randint(*limits)
            direction = rng.choice((1, 1, 1, 2, 2, 4, 8, 4, 8, 5, 6, 9, 10, 0))
        held -= 1
        pressed = frame % period == 0 if period else rng.random() < fire
        yield direction | (16 if pressed else 0)


def frame_clock(monitor, path, position):
    """Read VICE's clock independently of the game's frame counters."""
    name = bytes(path)
    monitor.command(0x41, b'\0\0' + bytes([len(name)]) + name)
    data = path.read_bytes()
    # VSF module header (16-byte name, two version bytes, four-byte length).
    offset = data.index(b'MAINCPU\0') + 22
    clock = int.from_bytes(data[offset : offset + 8], 'little')
    assert (clock - position) % FRAME_CYCLES == 0, 'Expected a PAL x64sc snapshot'
    return clock - position


def run(args, game, title, disk, case):
    house, level, frames, seed, *firing = case
    out = args.output / f'house-{house}-{level}-{seed}'
    # The return from video_frame follows logic and publication of the
    # next VIC list. The CPU may also have served several raster IRQs.
    calls = re.findall(r'^([0-9a-f]{4}) : .*?JSR .+\(video_frame\.', game.assembly, re.M)
    assert len(calls) == 1, 'Expected one video_frame call'
    end = int(calls[0], 16) + 3
    with (
        vice_session(args, out, disk=disk) as (monitor, stop),
        tempfile.TemporaryDirectory() as work,
    ):
        clock_file = Path(work) / 'clock.vsf'
        await_ready(monitor, stop, title, title.labels['screen_irq'], 'title_ready')
        load_from_title(monitor, stop, title, game)
        stop(game.labels['load_house'])
        monitor.write_byte(game.address('session', 'house'), house)
        monitor.write_byte(game.address('session', 'round'), level)
        stop(game.labels['run_field'])
        initial_audio = game.read(monitor, 'sound_frames')
        stop(end)
        assert monitor.memory(0x8000, 4) == b'MBH' + bytes([house])
        count = game.address('sound_overflows')
        state = game.address('field', 'state')
        lives = game.address('session', 'lives')
        start = min(count, state, lives)
        size = max(count, state, lives) - start + 1
        samples = []
        first = 0
        spans = 0
        for frame, mask in enumerate(joystick(frames, seed, *firing)):
            monitor.joystick(mask)
            line, cycle = monitor.raster_position()
            position = 63 * line + cycle
            data = monitor.memory(start, size)
            status = data[state - start]
            assert status in (1, 2, 5, 9), (case, frame, status)
            assert not data[count - start], ('SID overflow', case, frame)
            samples.append(position)
            if frame == first:
                base = frame_clock(monitor, clock_file, position)
            if status == 5 or frame + 1 == frames:
                elapsed = frame_clock(monitor, clock_file, position) - base
                assert elapsed == (frame - first) * FRAME_CYCLES, (case, frame, first, elapsed)
                spans += 1
                first = frame + 1
                if status == 5 and data[lives - start] == 1:
                    monitor.write_byte(lives, 4)
            if frame + 1 < frames:
                monitor.advance(end)
        # Include the last frame's bookkeeping in the checks.
        stop(game.labels['play_frame'])
        assert game.check_clock(monitor) == frames + 1
        audio = (game.read(monitor, 'sound_frames') - initial_audio) & 65535
        assert audio == frames, ('SID frame count', case, frames, audio)
        counts = {name: game.read(monitor, name) for name in COUNTERS}
        assert not counts['shortened_shots'] and not counts['deferred_actors'], (case, counts)
        return {
            'house': house,
            'round_index': level,
            'seed': seed,
            'frames': frames,
            'clock_spans': spans,
            'audio_frames': audio,
            'median_cycle': int(statistics.median(samples)),
            'p99_cycle': sorted(samples)[frames * 99 // 100],
            'last_cycle': max(samples),
            **counts,
        }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vice', default='x64sc')
    parser.add_argument('--build', type=Path, default=ROOT / 'build/release')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--extended', action='store_true')
    args = parser.parse_args()
    args.loader = 'sparkle'
    args.build = args.build.resolve()
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    title, game = (Symbols(args.build, name) for name in ('title', 'game'))
    disk = args.output / 'monster-bash.d64'
    shutil.copyfile(args.build / disk.name, disk)
    results = []
    for case in CASES + (EXTENDED if args.extended else ()):
        item = run(args, game, title, disk, case)
        results.append(item)
        print(json.dumps(item), flush=True)
    report = {
        'status': 'PASS',
        'disk_sha256': hashlib.sha256(disk.read_bytes()).hexdigest(),
        'pal_cycles': FRAME_CYCLES,
        'runs': results,
    }
    (args.output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
