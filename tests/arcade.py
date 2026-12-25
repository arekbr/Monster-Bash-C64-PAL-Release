#!/usr/bin/env python3
"""Record comparable arcade and PAL input scenarios using local game media."""

import argparse
import csv
import hashlib
import json
import os
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

from machine import (
    ROOT,
    Symbols,
    await_ready,
    load_from_title,
    start_game,
    vice_session,
)


@dataclass(frozen=True)
class Phase:
    name: str
    tenths: int
    input_mask: int = 0

    def frames(self, hz):
        return self.tenths * hz // 10


PHASES = (
    Phase('idle', 2),
    Phase('hold', 10, 16),
    Phase('release', 6),
    Phase('tap', 3, 16),
    Phase('settle', 5),
    Phase('right', 23, 8),
    Phase('left', 12, 4),
    Phase('survive', 750),
)
FIELDS = ('frame', 'phase', 'x', 'y', 'lives', 'score', 'bonus', 'candles', 'shots')
ROUNDS = (0, 1, 2, 3, 4, 5, 6, 254, 255)


def read_trace(path):
    with path.open(newline='') as source:
        return [
            {key: value if key == 'phase' else int(value) for key, value in row.items()}
            for row in csv.DictReader(source)
        ]


def arcade_trace(args, out, house, phases, maze=None):
    schedule = out / 'arcade-input.csv'
    schedule.write_text(
        ''.join(f'{phase.name},{phase.frames(60)},{phase.input_mask}\n' for phase in phases)
    )
    env = dict(
        os.environ,
        SDL_VIDEODRIVER='dummy',
        SDL_AUDIODRIVER='dummy',
        MB_ARCADE_INPUT=str(schedule),
        MB_ARCADE_HOUSE=str(house),
        MB_ARCADE_TRACE=str(out / 'arcade.csv'),
        MB_ARCADE_ROUNDS=str(out / 'arcade-round-bonus.txt'),
    )
    env.pop('MB_MAZE_ROUND', None)
    if maze is not None:
        env.update(MB_MAZE_ROUND=str(maze), MB_MAZE_MAP=str(out / 'maze.bin'))
    env.pop('DISPLAY', None)
    env.pop('WAYLAND_DISPLAY', None)
    command = [
        args.mame,
        'monsterb',
        '-rompath',
        str(args.rompath),
        '-noreadconfig',
        '-nowriteconfig',
        '-cfg_directory',
        str(out / 'mame-cfg'),
        '-nvram_directory',
        str(out / 'mame-nvram'),
        '-video',
        'none',
        '-sound',
        'none',
        '-nothrottle',
        '-skip_gameinfo',
        '-seconds_to_run',
        '100',
        '-autoboot_delay',
        '0',
        '-autoboot_script',
        str(ROOT / 'tests/arcade.lua'),
    ]
    with (out / 'mame.log').open('wb') as log:
        subprocess.run(
            command,
            cwd=out,
            env=env,
            stdin=subprocess.DEVNULL,
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=60,
            check=True,
        )
    log = (out / 'mame.log').read_text()
    assert 'ARCADE_TRACE_COMPLETE' in log and '[LUA ERROR]' not in log, 'Arcade observer failed'
    return read_trace(out / 'arcade.csv')


def c64_trace(args, out, house, phases):
    game = Symbols(args.build, 'game')
    title = Symbols(args.build, 'title')
    with vice_session(args, out) as (monitor, stop):
        breakpoint = start_game(monitor, stop, game, title, house)
        read = snapshot_reader(monitor, game)
        rows = []
        with (out / 'c64.csv').open('w', newline='') as trace:
            writer = csv.DictWriter(trace, FIELDS)
            writer.writeheader()
            for phase in phases:
                monitor.joystick(phase.input_mask)
                for _ in range(phase.frames(50)):
                    row = read()
                    row.update(frame=len(rows), phase=phase.name)
                    writer.writerow(row)
                    rows.append(row)
                    if phase.name == 'survive' and row['lives'] == 0:
                        game.check_clock(monitor)
                        return rows
                    monitor.advance(breakpoint)
        game.check_clock(monitor)
        return rows


def snapshot_reader(monitor, game):
    fields = {
        'x': ('hero', 'x'),
        'y': ('hero', 'y'),
        'lives': ('session', 'lives'),
        'score': ('session', 'score'),
        'bonus': ('field', 'bonus'),
        'candles': ('field', 'lit'),
        'shots': ('field', 'shot_count'),
    }
    addresses = {k: game.address(*v) for k, v in fields.items()}
    base = min(addresses.values())
    offsets = {k: v - base for k, v in addresses.items()}

    def read():
        data = monitor.memory(base, max(offsets.values()) + 3)
        row = {k: data[v] for k, v in offsets.items()}
        i = offsets['score']
        row['score'] = int(data[i : i + 3].hex()) * 100
        return row

    return read


def input_groups(rows, hz):
    groups = {phase.name: [row for row in rows if row['phase'] == phase.name] for phase in PHASES}
    for phase in PHASES[:-1]:
        assert len(groups[phase.name]) == phase.frames(hz), ('Missing input phase', phase.name)
    return groups


def start_state(rows):
    return {key: rows[0][key] for key in FIELDS[2:]}


def shot_edges(rows):
    return [
        after['phase']
        for before, after in zip(rows, rows[1:])
        for _ in range(after['shots'] - before['shots'])
    ]


def summarize(rows, hz):
    groups = input_groups(rows, hz)
    first = rows[0]
    right, left = groups['right'], groups['left']
    assert right[-1]['x'] > right[0]['x'] and left[-1]['x'] < left[0]['x'], (
        'Direction change missing'
    )
    assert all(row['y'] == first['y'] for row in right + left), 'Player left the floor'
    score_changes = [
        after for before, after in zip(right, right[1:]) if after['score'] != before['score']
    ]
    candle_changes = [
        after for before, after in zip(right, right[1:]) if after['candles'] != before['candles']
    ]
    assert len(score_changes) == len(candle_changes) == 1, 'Expected one natural candle contact'
    scored, lit = score_changes[0], candle_changes[0]
    assert abs(scored['frame'] - lit['frame']) <= 1, 'Points and candle contact did not coincide'
    mask = lit['candles']
    assert mask and not (mask & (mask - 1)), 'Expected exactly one lit candle'
    deaths = [after for before, after in zip(rows, rows[1:]) if after['lives'] != before['lives']]
    respawn = None
    if len(deaths) >= 2:
        respawn = next(
            (
                row
                for row in rows[deaths[0]['frame'] : deaths[1]['frame']]
                if row['x'] == first['x'] and row['y'] == first['y'] and row['candles'] == 0
            ),
            None,
        )
    return {
        'start': start_state(rows),
        'shot_edges': shot_edges(rows),
        'candle': {
            'x': scored['x'],
            'y': scored['y'],
            'score': scored['score'],
            'candles': mask,
            'bonus': lit['bonus'],
        },
        'lives': [first['lives']] + [row['lives'] for row in deaths],
        'death_scores': [row['score'] for row in deaths],
        'death_bonuses': [row['bonus'] for row in deaths],
        'first_respawn': {key: respawn[key] for key in ('x', 'y', 'lives', 'score', 'candles')}
        if respawn
        else None,
        'walk_px_s': round((right[-1]['x'] - right[0]['x']) * hz / (len(right) - 1), 2),
        'first_death_seconds': round(deaths[0]['frame'] / hz, 3) if deaths else None,
    }


def compare(arcade, c64):
    assert arcade['start'] == c64['start'], 'Cold first-house state differs from the arcade'
    assert arcade['start']['lives'] == 3 and arcade['start']['score'] == 0, (
        'Invalid starting session'
    )
    assert abs(c64['walk_px_s'] - 40) <= 1, c64['walk_px_s']
    assert abs(arcade['walk_px_s'] - c64['walk_px_s']) < 3, 'Unexpected walking speed'
    assert arcade['shot_edges'] == c64['shot_edges'] == ['hold', 'tap'], (
        'Shot edge behavior differs'
    )
    assert arcade['candle'] == c64['candle'] and arcade['candle']['score'] == 100, (
        'Candle contact differs'
    )
    assert arcade['lives'] == c64['lives'] == [3, 2, 1, 0], 'Life-loss sequence differs'
    assert arcade['death_scores'] == c64['death_scores'] == [100] * 3, 'Score changed at death'
    assert arcade['death_bonuses'] == c64['death_bonuses'] == [arcade['candle']['bonus']] * 3, (
        'Bonus changed at death'
    )
    assert (
        arcade['first_respawn'] is not None and arcade['first_respawn'] == c64['first_respawn']
    ), 'First respawn did not restore the player and candle state'


def compare_later(arcade, c64, house):
    assert start_state(arcade) == start_state(c64), ('Later-house spawn differs', house)
    assert shot_edges(arcade) == shot_edges(c64) == ['hold', 'tap'], ('Shot edges differ', house)
    report = {'start': start_state(arcade), 'shot_edges': shot_edges(arcade)}
    for label, rows, hz in (('arcade', arcade, 60), ('c64', c64, 50)):
        groups = input_groups(rows, hz)
        right, left = groups['right'], groups['left']
        assert all(row['y'] == rows[0]['y'] and row['lives'] == 3 for row in rows), (label, house)
        assert right[-1]['x'] > right[0]['x'], ('Right input did not move', label, house)
        report[label] = {'right_end_x': right[-1]['x'], 'left_end_x': left[-1]['x']}
        if house == 2:
            assert left[-1]['x'] < left[0]['x'], ('Castle reversal missing', label)
        else:
            assert all(row['x'] == right[-1]['x'] for row in left), (
                'Cemetery barrier differed',
                label,
            )
    if house == 3:
        assert report['arcade'] == report['c64'], 'Cemetery barrier position differs'
    return report


def check_maze(args, level):
    """Match the actual post-$67B0 arcade grid, then check every VIC gate."""
    out = args.output / f'maze-{level + 1}'
    out.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out) as name:
        capture = Path(name)
        arcade_trace(args, capture, 3, (Phase('idle', 5),), level)
        source = (capture / 'maze.bin').read_bytes()
    assert len(source) == 28 * 25
    # The arcade overlays the sword, player and boss on top of empty cells.
    sprites = {
        (13, 4): (60, 61, 62, 63),
        (2, 27): (96, 97, 99, 100),
        (23, 27): (128, 129, 131, 132),
    }
    for (x, y), glyphs in sprites.items():
        cell = (y - 4) * 28 + x
        assert tuple(source[cell : cell + 2] + source[cell + 28 : cell + 30]) == glyphs
    assert sum(value > 4 for value in source) == 12
    expected = bytes(value if value < 5 else 0 for value in source)
    gates = {i // 28 * 40 + i % 28 + 6: k for i, k in enumerate(expected) if k >= 2}
    title, game = Symbols(args.build, 'title'), Symbols(args.build, 'game')
    samples = []
    interactive = []
    with vice_session(args, out) as (monitor, stop):
        await_ready(monitor, stop, title, title.labels['screen_irq'], 'title_ready')
        load_from_title(monitor, stop, title, game, 3)
        monitor.write_byte(game.address('session', 'round'), level)
        at = game.labels['play_frame']
        await_ready(monitor, stop, game, at)
        grid = monitor.memory(0x7C00, 960)
        actual = bytes(grid[y * 32 + x] for y in range(4, 29) for x in range(28))
        assert actual == expected, ('Wrong maze', level)
        assert game.state(monitor, 'hero', count=2) == bytes([16, 216])
        assert game.value(monitor, 'foes', 'x') == 184
        assert game.value(monitor, 'foes', 'y') == 216
        assert monitor.memory(0x4400 + 19, 2) == bytes([80, 81])
        assert monitor.memory(0x4400 + 59, 2) == bytes([82, 83])
        candle = (18 + level - 4) * 40 + 19
        assert monitor.memory(0x4400 + candle, 2) == bytes([242, 243])
        # Trigger the real switch by moving the player to its coordinates.
        # The input tape test covers unassisted progress through the maze.
        for color, x, y in ((1, 2, 27), (2, 13, 27), (0, 1, 15), (1, 25, 15)):
            monitor.write_byte(game.address('hero', 'x'), x * 8)
            monitor.write_byte(game.address('hero', 'y'), y * 8)
            gate_frame = 0
            for elapsed in range(1, 41):
                monitor.advance(at)
                remaining = game.read(monitor, 'maze_left')
                if remaining <= 4 and not gate_frame:
                    gate_frame = elapsed
                    picture = monitor.memory(0x4400, 1000)
                    assert all(
                        (picture[pos] == 1) == (kind == 2 + color) for pos, kind in gates.items()
                    ), (level, color, gate_frame)
                if not remaining and not game.read(monitor, 'floor_left'):
                    break
            else:
                raise AssertionError('The colour change did not finish')
            assert game.value(monitor, 'field', 'color') == color
            screen = monitor.memory(0x4400, 1000)
            inks = monitor.memory(0xD800, 1000)
            for pos, kind in gates.items():
                assert (screen[pos] == 1) == (kind == 2 + color), (
                    level,
                    color,
                    pos,
                    kind,
                    screen[pos],
                )
                if kind == 2 + color:
                    assert inks[pos] & 15 == (6, 5, 2)[color]
            assert inks[3 * 40 + 10] & 15 == (6, 5, 2)[color]
            assert 0 < gate_frame <= 3 and elapsed <= 7, (level, color, gate_frame, elapsed)
            interactive.append(gate_frame)
            samples.append(elapsed)
            game.check_clock(monitor)
    return {
        'level': level + 1,
        'matched_cells': len(actual),
        'gates': len(gates),
        'gate_frames': interactive[1:],
        'palette_frames': samples[1:],
    }


def resident_image(monitor):
    # Both samples are at entry to play_frame, with RAM visible at $A000 and
    # $E000. NEXT skips combat, so even the patched mask operands must match.
    ranges = (
        (0x0900, 0x3700),
        (0x4000, 0x4200),
        (0x4800, 0x5400),
        (0x5640, 0x5F80),
        (0x9800, 0xD000),
        (0xE000, 0xFFF0),
    )
    return b''.join(monitor.memory(start, end - start) for start, end in ranges)


def check_rounds(args, bonus_table):
    assert len(bonus_table) == 6
    game, title = Symbols(args.build, 'game'), Symbols(args.build, 'title')
    cases = []
    with vice_session(args, args.output / 'transitions') as (monitor, stop):
        at = start_game(monitor, stop, game, title)
        assert game.value(monitor, 'field', 'bonus') == bonus_table[0]
        resident = resident_image(monitor)
        for initial in ROUNDS:
            for field, value in (('round', initial), ('lives', 2), ('difficulty', 2)):
                monitor.write_byte(game.address('session', field), value)
            monitor.write_byte(game.address('session', 'score') + 2, 0x42)
            observed = []
            for target in (2, 3, 1):
                # Skip to NEXT. The shared loop and real D64 loader do the rest.
                monitor.write_byte(game.address('field', 'state'), 6)
                monitor.advance(at)
                rnd = (initial + (target == 1)) & 255
                expected = bytes((0, 0, 0x42, 2, 0, rnd, 2, target))
                actual = game.state(monitor, 'session', count=8)
                assert actual == expected, (initial, target, actual, expected)
                bonus = game.value(monitor, 'field', 'bonus')
                assert bonus == bonus_table[min(rnd, 5)]
                assert monitor.memory(0x8000, 4) == b'MBH' + bytes([target])
                assert resident_image(monitor) == resident, (
                    'Resident memory changed',
                    initial,
                    target,
                )
                game.check_clock(monitor)
                observed.append({'house': target, 'round': rnd, 'bonus': bonus})
            cases.append({'seed_round': initial, 'destinations': observed})
    return cases


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mame', default='mame')
    parser.add_argument('--vice', default='x64sc')
    parser.add_argument('--loader', choices=('sparkle', 'kernal'), default='sparkle')
    parser.add_argument('--rompath', type=Path, required=True)
    parser.add_argument('--build', type=Path, default=ROOT / 'build/release')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.rompath = args.rompath.resolve()
    args.build = args.build.resolve()
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    with (args.output / 'rom-check.log').open('wb') as log:
        subprocess.run(
            [args.mame, 'monsterb', '-rompath', str(args.rompath), '-verifyroms'],
            check=True,
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=15,
        )
    arcade = arcade_trace(args, args.output, 1, PHASES)
    c64 = c64_trace(args, args.output, 1, PHASES)
    source = summarize(arcade, 60)
    port = summarize(c64, 50)
    compare(source, port)
    later_houses = {}
    for house in (2, 3):
        out = args.output / f'house-{house}'
        out.mkdir(exist_ok=True)
        later_arcade = arcade_trace(args, out, house, PHASES[:-1])
        later_c64 = c64_trace(args, out, house, PHASES[:-1])
        later_houses[house] = compare_later(later_arcade, later_c64, house)
    bonus = [
        int(line) for line in (args.output / 'arcade-round-bonus.txt').read_text().splitlines()
    ]
    report = {
        'status': 'PASS',
        'frames': {'arcade': len(arcade), 'c64': len(c64)},
        'first_house': {'arcade': source, 'c64': port},
        'later_house_inputs': later_houses,
        'arcade_round_bonuses': bonus,
        'cemetery': [check_maze(args, level) for level in range(3)],
        'controlled_round_transfers': check_rounds(args, bonus),
        'disk_sha256': hashlib.sha256((args.build / 'monster-bash.d64').read_bytes()).hexdigest(),
    }
    (args.output / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
