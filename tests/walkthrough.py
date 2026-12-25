#!/usr/bin/env python3
"""Replay three complete rounds, lose the remaining lives and start again.

Only joystick input reaches the machine. The monitor observes the running
program and disk, without injecting state or skipping gameplay.
"""

import argparse
import hashlib
import json
import re
import shutil
import struct
from pathlib import Path

from machine import ROOT, Symbols, await_ready, load_from_title, vice_session
from scores import press, row

TAPE = Path(__file__).with_name('rounds.json')


def inputs(segments):
    return bytes(mask for duration, mask in segments for _ in range(duration))


def expect_card(monitor, stop, game, number):
    irq = game.labels['screen_irq']
    stop(irq)
    message = f'ROUND {number}' if number > 1 else 'PLAYER 1'
    address = 0x4400 + 8 * 40 + (14 if number > 1 else 16)
    expected = bytes(ord(c) - 32 for c in message)
    for _ in range(10):
        if monitor.memory(address, len(expected)) == expected:
            return
        monitor.advance(irq)
    raise AssertionError(f'Card missing for {message}')


def boot(monitor, stop, title, game):
    await_ready(monitor, stop, title, title.labels['screen_irq'], 'title_ready')
    load_from_title(monitor, stop, title, game)
    expect_card(monitor, stop, game, 1)


def begin(monitor, stop, game, first_mask):
    stop(game.labels['run_field'])
    monitor.joystick(first_mask)
    at = game.labels['play_frame']
    await_ready(monitor, stop, game, at)
    return at


def run_house(monitor, stop, game, step):
    tape = inputs(step['input'])
    house = step['house']
    at = begin(monitor, stop, game, tape[0])
    before = game.check_clock(monitor)
    sid = game.read(monitor, 'sound_frames')
    assert monitor.memory(0x8000, 4) == b'MBH' + bytes([house])
    assert game.value(monitor, 'session', 'house') == house
    assert game.value(monitor, 'session', 'round') + 1 == step['round']
    for frame in range(1, len(tape)):
        if tape[frame] != tape[frame - 1]:
            monitor.joystick(tape[frame])
        monitor.advance(at)
        if frame == step['victory']:
            assert game.value(monitor, 'field', 'state') == 3, (
                'Missing victory',
                step['round'],
                house,
            )
    assert game.value(monitor, 'field', 'state') == 4, ('Missing exit', house)
    monitor.joystick(0)
    stop(game.labels['load_house'])
    frames = game.check_clock(monitor, pending=0) + 1 - before
    audio = (game.read(monitor, 'sound_frames') - sid) & 65535
    assert audio == frames == len(tape), ('Unexpected frame count', audio, frames, len(tape))
    score = int(game.state(monitor, 'session', 'score', 3).hex()) * 100
    lives = game.value(monitor, 'session', 'lives')
    assert lives == step['lives'] and score == step['score'], (house, score, lives)
    assert game.value(monitor, 'session', 'house') == house % 3 + 1
    assert game.value(monitor, 'session', 'round') == step['round'] - (house != 3)
    if house == 3:
        expect_card(monitor, stop, game, step['round'] + 1)
    return {
        'house': house,
        'round': step['round'],
        'frames': frames,
        'audio_frames': audio,
        'score': score,
        'lives': lives,
    }


def check_restart(monitor, stop, game, title, expected):
    at = begin(monitor, stop, game, 0)
    assert game.value(monitor, 'session', 'round') == 3
    lives = [game.value(monitor, 'session', 'lives')]
    held = False
    for _ in range(7500):
        current = game.value(monitor, 'session', 'lives')
        if current != lives[-1]:
            lives.append(current)
        if current == 1 and not held and game.value(monitor, 'field', 'state') == 2:
            held = True
            monitor.joystick(16)
        if not current:
            break
        monitor.advance(at)
    assert lives == [4, 3, 2, 1, 0] and held, lives
    # Holding FIRE through the last death must leave the message visible.
    stop(at, 25)
    assert game.value(monitor, 'field', 'state') == 7
    for offset, text in ((835, 'GAME'), (915, 'OVER')):
        assert monitor.memory(0x4400 + offset, 4) == bytes(128 + ord(c) for c in text)
    frames = game.check_clock(monitor)
    monitor.joystick(0)
    stop(at, 3)
    monitor.joystick(16)
    stop(0x0400)
    assert monitor.memory(0x0450, 4) == b'MBHS'
    assert int(monitor.memory(0x0454, 3).hex()) * 100 == expected
    stop(0x080D)
    monitor.joystick(0)
    irq = title.labels['screen_irq']
    await_ready(monitor, stop, title, irq, 'title_ready')
    assert title.read(monitor, 'title_page') == 2
    assert title.read(monitor, 'score_entry') == 0
    assert row(monitor, 0) == ('AAA', str(expected))
    press(monitor, irq, 16)
    assert title.read(monitor, 'score_entry') == 5
    assert title.read(monitor, 'score_save_failed') == 0
    load_from_title(monitor, stop, title, game)
    expect_card(monitor, stop, game, 1)
    at = begin(monitor, stop, game, 8)
    assert game.state(monitor, 'session', 'score', 8) == bytes([0, 0, 0, 3, 0, 0, 1, 1])
    start = game.value(monitor, 'hero', 'x')
    stop(at, 20)
    assert game.value(monitor, 'hero', 'x') == start + 16
    game.check_clock(monitor)
    return {'life_counts': lives, 'through_game_over': frames, 'restart_lives': 3}


def check_candles(args, tape, game, title, disk):
    """Light all five candles and check $2C75 through the award at $2CA8."""
    route = inputs(tape['five_candles'])
    with vice_session(args, args.output / 'candles', disk=disk) as (monitor, stop):
        boot(monitor, stop, title, game)
        at = begin(monitor, stop, game, route[0])
        for k, mask in enumerate(route):
            following = route[k + 1] if k + 1 < len(route) else 24
            if following != mask:
                monitor.joystick(following)
            monitor.advance(at)
        assert game.value(monitor, 'field', 'state') == 9
        assert game.value(monitor, 'field', 'lit') == 31
        assert game.state(monitor, 'session', 'score', 3) == bytes([0, 0, 7])
        hero = game.state(monitor, 'hero', count=2)
        shots = game.read(monitor, 'shots_fired')
        cells = struct.unpack('<10H', monitor.memory(0x8040, 20))
        changes = []
        last = None
        for elapsed in range(1, 157):
            monitor.advance(at)
            if elapsed == 156:
                break
            inks = monitor.memory(0xD800, 1000)
            palette = {inks[p] & 7 for p in cells}
            assert len(palette) == 1, (elapsed, palette)
            current = palette.pop()
            if current != last:
                changes.append((elapsed, current))
                last = current
        assert [c for t, c in changes] == [1, 7] * 4 + [1, 3], changes
        assert [t for t, c in changes] == [1, 15, 29, 43, 57, 72, 86, 100, 114, 128], changes
        assert game.state(monitor, 'hero', count=2) == hero
        assert game.read(monitor, 'shots_fired') == shots
        assert game.value(monitor, 'field', 'state') == 1
        assert game.value(monitor, 'field', 'spent') == 159
        assert game.state(monitor, 'session', 'score', 3) == bytes([0, 0, 0x17])
        assert game.check_clock(monitor) == len(route) + 157
        return {'approach': len(route), 'pause': elapsed, 'palette_changes': changes, 'score': 1700}


def check_castle_roof(args, tape, game, title, disk):
    """Use the castle door and fire along the roof while a wolf crosses it."""
    irq = game.assembly.split('cs_raster_irq:', 1)[1].split('-----', 1)[0]
    stores = {}
    for kind, slot, address in re.findall(
        r'\(cs_(y|ptr)\[0\] \+ (8|9|10|11)\)\n([0-9a-f]{4}) : 8d .*STA ', irq
    ):
        stores[int(address, 16) + 3] = kind, int(slot)
    assert len(stores) == 8
    counts = {'y': 0, 'ptr': 0}
    pointers = set()
    with vice_session(args, args.output / 'castle-roof', disk=disk) as (monitor, stop):
        boot(monitor, stop, title, game)
        run_house(monitor, stop, game, tape['houses'][0])
        roof = tape['castle_roof']
        approach = inputs(tape['houses'][1]['input'])[: roof['approach']]
        frames = approach + inputs(roof['input'])
        at = begin(monitor, stop, game, frames[0])
        for k, mask in enumerate(frames):
            if k == len(approach):
                assert game.value(monitor, 'hero', 'y') == 40
                for address in stores:
                    monitor.checkpoint(address)
            monitor.joystick(frames[k + 1] if k + 1 < len(frames) else 0)
            while (address := monitor.advance()) != at:
                kind, index = stores[address]
                position = monitor.registers()
                base = position['X'] + index
                target = monitor.memory(game.address('cs_y') + base, 1)[0]
                if target != 59:
                    continue
                pointer = monitor.memory(game.address('cs_ptr') + base, 1)[0]
                assert position['LIN'] < target, (kind, position, pointer)
                register = (0xD001 + (index - 8) * 2) if kind == 'y' else 0x47F8 + index - 8
                assert monitor.memory(register, 1)[0] == (target if kind == 'y' else pointer)
                counts[kind] += 1
                pointers.add(pointer)
        game.check_clock(monitor)
    assert counts['y'] == counts['ptr'] and counts['ptr'] > 0, counts
    assert any(p in (89, 90) or 181 <= p <= 193 for p in pointers), sorted(pointers)
    return {'writes': counts, 'pointers': sorted(pointers)}


def run(args, tape):
    title, game = (Symbols(args.build, name) for name in ('title', 'game'))
    original = args.build / 'monster-bash.d64'
    digest = hashlib.sha256(original.read_bytes()).hexdigest()
    disk = args.output / original.name
    shutil.copyfile(original, disk)
    candles = check_candles(args, tape, game, title, disk)
    roof = check_castle_roof(args, tape, game, title, disk)
    steps = []
    with vice_session(args, args.output / 'run', disk=disk) as (monitor, stop):
        boot(monitor, stop, title, game)
        for step in tape['houses']:
            steps.append(run_house(monitor, stop, game, step))
        assert [s['house'] for s in steps] == [1, 2, 3] * 3
        restart = check_restart(monitor, stop, game, title, steps[-1]['score'])
    assert disk.read_bytes() != original.read_bytes()
    assert hashlib.sha256(original.read_bytes()).hexdigest() == digest
    return {
        'status': 'PASS',
        'disk_sha256': digest,
        'castle_roof': roof,
        'houses': steps,
        'restart': restart,
        'candles': candles,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vice', default='x64sc')
    parser.add_argument('--build', type=Path, default=ROOT / 'build/release')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.build = args.build.resolve()
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    args.loader = 'sparkle'
    report = json.dumps(run(args, json.loads(TAPE.read_text())), indent=2) + '\n'
    (args.output / 'report.json').write_text(report)
    print(report, end='')


if __name__ == '__main__':
    main()
