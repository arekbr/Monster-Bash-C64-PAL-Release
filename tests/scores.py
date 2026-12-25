#!/usr/bin/env python3
"""Check joystick initials and score persistence across C64 restarts."""

import argparse
import json
import re
import shutil
from pathlib import Path

from machine import ROOT, Symbols, await_ready, load_from_title, vice_session


def press(monitor, at, buttons):
    monitor.joystick(buttons)
    for _ in range(4):
        monitor.advance(at)
    monitor.joystick(0)
    for _ in range(4):
        monitor.advance(at)


def row(monitor, index):
    screen = 0x4400 + (7 + 2 * index) * 40
    initials = ''.join(chr(x + 32) for x in monitor.memory(screen + 14, 3))
    digits = ''.join(chr(x + 32) for x in monitor.memory(screen + 24, 8)).strip()
    return initials, digits


def submit_result(monitor, stop, scene, title, house, result):
    load_from_title(monitor, stop, title, scene, house)
    at = scene.labels['play_frame']
    await_ready(monitor, stop, scene, at)
    assert scene.value(monitor, 'session', 'house') == house
    address = scene.address('session', 'score')
    terminal = scene.address('field', 'state')
    value = 7  # GAME_OVER
    # Supply a final score to the game-over branch. Loading and user input
    # after this point use the actual disk and joystick paths.
    for i, byte in enumerate(result):
        monitor.write_byte(address + i, byte)
    monitor.write_byte(terminal, value)
    for _ in range(8):
        monitor.advance(at)
    assert monitor.memory(terminal, 1) == bytes([value]), (house, monitor.memory(terminal, 1))
    monitor.joystick(16)
    stop(0x0400)
    assert monitor.memory(0x0450, 7) == b'MBHS' + result, (house, monitor.memory(0x0450, 7))
    stop(0x080D)
    monitor.joystick(0)
    await_ready(monitor, stop, title, title.labels['screen_irq'], 'title_ready')


def check_missing_read(args, pristine, title, scene):
    """The saver wrote real data, but the read after it returns nothing."""
    out = args.output / 'no-readback'
    out.mkdir(exist_ok=True)
    disk = out / pristine.name
    shutil.copyfile(pristine, disk)
    irq = title.labels['screen_irq']
    code = title.assembly.split('score_disk_io:', 1)[1].split('--------', 1)[0]
    call = int(re.search(r'^([0-9a-f]+) : .*JSR \$019c', code, re.M).group(1), 16)
    with vice_session(args, out, disk=disk) as (monitor, stop):
        await_ready(monitor, stop, title, irq, 'title_ready')
        # Exercise wraparound while entering a score on a blank disk.
        submit_result(monitor, stop, scene, title, 1, b'\0\0\x01')
        press(monitor, irq, 2)
        assert row(monitor, 0) == ('ZAA', '100')
        press(monitor, irq, 1)
        assert row(monitor, 0) == ('AAA', '100')
        monitor.joystick(16)
        stop(call)
        assert title.read(monitor, 'score_disk_bundle') == 0x14
        monitor.advance(call)
        assert title.read(monitor, 'score_locked') == 0
        assert title.read(monitor, 'score_disk_pages') == 1
        assert monitor.memory(0x700, 3) == b'HSC'
        monitor.advance(call)
        assert title.read(monitor, 'score_disk_pages') == 0
        assert monitor.memory(0x700, 1) == b'\0'
        # Substitute RTS only for this verification read in emulator RAM.
        original = monitor.memory(0x19C, 1)[0]
        monitor.write_byte(0x19C, 0x60)
        stop(call + 3)
        monitor.write_byte(0x19C, original)
        monitor.joystick(0)
        stop(irq, 8)
        assert title.read(monitor, 'score_save_failed') == 1
        assert title.read(monitor, 'score_active_slot') == 2
        message = b'DISK WRITE FAILED'
        assert monitor.memory(0x4400 + 19 * 40 + 11, len(message)) == bytes(c - 32 for c in message)
    assert pristine.read_bytes() != disk.read_bytes()


def check_write_protect(args, pristine, title, game):
    """Use the drive sensor. A track cache can hide a refused file write."""
    out = args.output / 'write-protected'
    out.mkdir(exist_ok=True)
    disk = out / pristine.name
    shutil.copyfile(pristine, disk)
    irq = title.labels['screen_irq']
    with vice_session(args, out, disk=disk, read_only=True) as (monitor, stop):
        await_ready(monitor, stop, title, irq, 'title_ready')
        submit_result(monitor, stop, game, title, 1, bytes([0, 1, 0x23]))
        press(monitor, irq, 16)
        assert title.read(monitor, 'score_locked')
        assert title.read(monitor, 'score_save_failed') == 1
        assert title.read(monitor, 'score_active_slot') == 2
        assert title.read(monitor, 'score_disk_bundle') == 0x14  # No saver call.
        message = b'DISK IS READ ONLY'
        assert monitor.memory(0x4400 + 19 * 40 + 11, len(message)) == bytes(c - 32 for c in message)
        load_from_title(monitor, stop, title, game)
        stop(game.labels['play_frame'])
        assert game.value(monitor, 'session', 'house') == 1
        assert game.value(monitor, 'session', 'lives') == 3
        assert game.check_clock(monitor) == 1
    assert disk.read_bytes() == pristine.read_bytes()


def check_quick_restart(args, pristine, title, game):
    """The drive phase used to leave the menu drawing after FIRE came up."""
    out = args.output / 'quick-restart'
    out.mkdir(exist_ok=True)
    disk = out / pristine.name
    shutil.copyfile(pristine, disk)
    irq = title.labels['screen_irq']
    with vice_session(args, out, disk=disk, drive_rpm=297) as (monitor, stop):
        await_ready(monitor, stop, title, irq, 'title_ready')
        submit_result(monitor, stop, game, title, 1, bytes([0, 1, 0x33]))
        press(monitor, irq, 16)
        assert title.read(monitor, 'score_active_slot') == 0
        assert title.read(monitor, 'screen_released') == 1
        assert row(monitor, 0) == ('AAA', '13300')
        assert monitor.memory(0x4400 + 8 * 40 + 14, 3) == bytes(3)
        load_from_title(monitor, stop, title, game)
        stop(game.labels['play_frame'])
        assert game.value(monitor, 'session', 'lives') == 3
        assert game.check_clock(monitor) == 1
    assert disk.read_bytes() != pristine.read_bytes()


def run(args):
    disk = args.output / 'monster-bash.d64'
    pristine = args.build / disk.name
    shutil.copyfile(pristine, disk)
    title = Symbols(args.build, 'title')
    irq = title.labels['screen_irq']
    cases = [
        (1, b'\x00\x00\x83', 'BBC', 0),
        (2, b'\x00\x01\x23', 'ABA', 0),
        (3, b'\x00\x00\x25', 'CAA', 2),
    ]
    expected = []
    previous = disk.read_bytes()
    newest_sectors = []
    for house, result, initials, position in cases:
        output = args.output / f'house-{house}'
        output.mkdir(exist_ok=True)
        scene = Symbols(args.build, 'game')
        with vice_session(args, output, 'monster-bash', disk) as (monitor, stop):
            await_ready(monitor, stop, title, irq, 'title_ready')
            press(monitor, irq, 4)
            assert title.read(monitor, 'title_page') == 2
            assert [row(monitor, i) for i in range(len(expected))] == expected
            press(monitor, irq, 8)
            assert title.read(monitor, 'title_page') == 0
            submit_result(monitor, stop, scene, title, house, result)
            assert title.read(monitor, 'title_page') == 2
            assert title.read(monitor, 'score_entry') == position, (
                house,
                title.read(monitor, 'score_entry'),
            )
            for char in '^/':
                glyph = monitor.memory(0x6000 + 8 * (ord(char) - 32), 8)
                assert any(glyph), ('Missing editor glyph', char)
            for i, letter in enumerate(initials):
                if i:
                    press(monitor, irq, 8)
                caret = monitor.memory(0x4400 + (8 + 2 * position) * 40 + 14, 3)
                cursor = bytearray(3)
                cursor[i] = ord('^') - 32
                assert caret == cursor, ('Initials cursor', caret)
                for _ in range(ord(letter) - ord('A')):
                    press(monitor, irq, 1)
            score = str(int(result.hex()) * 100)
            assert row(monitor, position) == (initials, score)
            press(monitor, irq, 16)
            assert title.read(monitor, 'score_entry') == 5
            assert title.read(monitor, 'score_save_failed') == 0
            expected.insert(position, (initials, score))
            assert [row(monitor, i) for i in range(len(expected))] == expected
        saved = disk.read_bytes()
        newest_sectors = [
            i for i in range(0, len(saved), 256) if saved[i : i + 256] != previous[i : i + 256]
        ]
        assert 1 <= len(newest_sectors) <= 2, newest_sectors
        previous = saved
    output = args.output / 'reopen'
    output.mkdir(exist_ok=True)
    with vice_session(args, output, 'monster-bash', disk) as (monitor, stop):
        await_ready(monitor, stop, title, irq, 'title_ready')
        press(monitor, irq, 4)
        assert [row(monitor, i) for i in range(len(expected))] == expected
    # Replace the latest saved slot by its blank sectors and reboot. The
    # previous table must still load from the other slot.
    output = args.output / 'recover'
    output.mkdir(exist_ok=True)
    recovered_disk = output / disk.name
    restored = bytearray(previous)
    empty = pristine.read_bytes()
    for i in newest_sectors:
        restored[i : i + 256] = empty[i : i + 256]
    recovered_disk.write_bytes(restored)
    with vice_session(args, output, 'monster-bash', recovered_disk) as (monitor, stop):
        await_ready(monitor, stop, title, irq, 'title_ready')
        press(monitor, irq, 4)
        assert [row(monitor, i) for i in range(2)] == expected[:2]
        assert row(monitor, 2) == ('---', '--------')
    check_missing_read(args, pristine, title, scene)
    check_write_protect(args, pristine, title, scene)
    check_quick_restart(args, pristine, title, scene)
    return {
        'status': 'PASS',
        'saved': expected,
        'recovered': expected[:2],
        'missing_read_detected': True,
        'write_protect_detected': True,
        'quick_restart': True,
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
    report = json.dumps(run(args), indent=2) + '\n'
    (args.output / 'report.json').write_text(report)
    print(report, end='')


if __name__ == '__main__':
    main()
