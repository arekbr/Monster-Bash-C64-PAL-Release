#!/usr/bin/env python3
"""Boot a fresh disk and measure gameplay and raster deadlines in x64sc."""

import argparse
import json
import re
import struct
from pathlib import Path

from machine import ROOT, Symbols, load_from_title, start_game, vice_session


def check_raster_seam(monitor, symbols, stop):
    irq = symbols.assembly.split('cs_raster_irq:', 1)[1].split('--------', 1)[0]
    writes = re.findall(r'^([a-f0-9]+)\s*:\s*8[cde] 21 d0 ST[AXY]\b', irq, re.M | re.I)
    assert len(writes) in (3, 4), 'Expected top, sky and seam background writes'
    sky = int(writes[1], 16)
    for enabled, extra_y in ((0x0F, 35), (0x1F, 35), (0x1F, 50)):
        seam_end = int(writes[-1 if extra_y == 50 else 2], 16) + 3
        for _ in range(64):
            stop(sky)
            for _ in range(300):
                if symbols.read(monitor, 'cs_display_sky'):
                    break
                monitor.advance(sky)
            else:
                raise AssertionError('The sky did not light up')
            # Overlap the roof and moon with a cloud and an extra sprite.
            # Only the displayed VIC registers are overridden.
            monitor.write_byte(0xD007, 35)
            monitor.write_byte(0xD009, extra_y)
            monitor.write_byte(0xD015, enabled)
            stop(seam_end)
            line, cycle = monitor.raster_position()
            assert line == 51 and 2 <= cycle <= 12, (enabled, extra_y, line, cycle)


def check_ntsc_roof(monitor, at):
    # The raster counter alone misses a skipped IRQ. Sample the fixed moon
    # above the text area while normal SID playback runs across raster zero.
    for frame in range(120):
        monitor.advance(at)
        display = monitor.command(0x84, b'\x01\x00')  # VIC, indexed pixels
        header_size, width, _, left, top = struct.unpack_from('<I4H', display)
        assert top >= 15, 'VICE display omits the upper border'
        start = header_size + 8 + (top - 15) * width + left + 48
        moon_pixels = sum(
            display[row : row + 16].count(6) for row in range(start, start + 15 * width, width)
        )
        assert moon_pixels == 64, ('First-house moon pixels', frame, moon_pixels)


def check_pressure(monitor, stop, game):
    """The ninth sprite needs a shared body plane. Keep all active contacts."""
    at = game.labels['play_frame']
    prepare = game.labels['video_frame']
    before = game.read(monitor, 'two_plane_frames')

    def overlap(xs):
        stop(prepare)
        monitor.write_byte(game.address('hero', 'y'), 120)
        for i, x in enumerate(xs):
            for field, value in (('x', x), ('y', 120), ('shape', 14 if i else 4), ('flags', 1)):
                monitor.write_byte(game.address('foes', field) + i, value)
        stop(at)
        assert game.state(monitor, 'foes', 'flags', 5) == bytes([1] * 5)
        game.check_clock(monitor)
        base = game.address('cs_ptr') + game.read(monitor, 'cs_display') * 24
        return monitor.memory(base + 7, 8)

    pointers = overlap((8, 38, 68, 98, 128))
    assert game.read(monitor, 'two_plane_frames') == before + 1
    assert pointers.count(174) == 4 and 164 in pointers and 165 in pointers
    assert (83 + game.read(monitor, 'cs_display')) in pointers
    # Coincident bats retain independent contacts and leave all player planes free.
    shared = game.read(monitor, 'coincident_bats')
    pointers = overlap((8, 38, 68, 98, 38))
    assert pointers.count(174) == 3
    assert game.read(monitor, 'coincident_bats') == shared + 1
    assert game.read(monitor, 'two_plane_frames') == before + 1
    # Force four flyers onto the five roof actors, moon and cloud. Only the
    # available channel may be used. No deferred actor may still cause hits.
    stop(prepare)
    before = game.read(monitor, 'deferred_actors')
    for i in range(1, 5):
        monitor.write_byte(game.address('foes', 'flags') + i, 1)
        monitor.write_byte(game.address('foes', 'y') + i, 16)
        monitor.write_byte(game.address('foes', 'x') + i, 30 * i + 8)
    stop(at)
    assert game.read(monitor, 'deferred_actors') == before + 3
    assert game.state(monitor, 'foes', 'flags', 5)[1:] == bytes([1, 4, 4, 4])
    game.check_clock(monitor)


def check_paired_shots(monitor, stop, game):
    """Compare the combined VIC sprite against each unshifted source pixel."""
    shots = game.address('shots')
    art = monitor.memory(0x5640, 128)
    before = game.read(monitor, 'joined_shots')
    shortened = game.read(monitor, 'shortened_shots')
    for test in range(65):
        stop(game.labels['video_frame'])
        for i in range(1, 5):
            monitor.write_byte(game.address('foes', 'flags') + i, 0)
        # Seven permanent roof slots. Only one more channel is available.
        dx, dy = test % 17, test % 14
        pair = [(dx, 0, test & 1), (0, dy, (test >> 1) & 1)]
        if test >= 51:
            pair = [(0, 0, 1), (0, test - 51, 1)]
        elif test >= 34:
            pair = [(dx, 0, 0), (0, 0, 0)]
        elif test >= 17:
            pair.reverse()
        rows = [0] * 21
        for slot, (x, y, orientation) in enumerate(pair):
            for j, b in enumerate((16 + x, 24 + y, 2, orientation, 50)):
                monitor.write_byte(shots + 5 * slot + j, b)
            for r in range(8):
                offset = 64 * orientation + r * 3
                rows[r + y] |= int.from_bytes(art[offset : offset + 3], 'big') >> x
        monitor.write_byte(game.address('field', 'shot_count'), 2)
        stop(game.labels['play_frame'])
        bank = game.read(monitor, 'cs_display')
        ptr = monitor.memory(game.address('cs_ptr') + bank * 24 + 7, 1)[0]
        horizontal = all(not y and not orientation for x, y, orientation in pair)
        vertical = all(not x and orientation for x, y, orientation in pair)
        slot = 126 if vertical else 87 if horizontal else 85
        assert ptr == slot + bank, (test, ptr)
        expected = b''.join(row.to_bytes(3, 'big') for row in rows)
        assert monitor.memory(0x4000 + ptr * 64, 63) == expected, pair
        assert monitor.memory(shots, 10)[4::5] == bytes([50, 50])
        game.check_clock(monitor)
    assert game.read(monitor, 'joined_shots') == before + 65
    assert game.read(monitor, 'shortened_shots') == shortened


def check_perch_shots(monitor, stop, game):
    """Two far-apart shots at the first roof need one empty bat channel."""
    shots = game.address('shots')
    art = monitor.memory(0x5680, 63)
    before = game.read(monitor, 'perch_shots')
    shortened = game.read(monitor, 'shortened_shots')
    for slot, bat in ((3, 9), (2, 6)):
        for y in range(16, 30):
            stop(game.labels['video_frame'])
            for i in range(1, 5):
                monitor.write_byte(game.address('foes', 'flags') + i, 0)
            monitor.write_byte(game.address('foes', 'flags') + bat, 0)
            x = 192 if y & 1 else 40
            pair = bytes([x, y, 2, 1, 50, 96, 38, 2, 1, 50])
            for i, value in enumerate(pair):
                monitor.write_byte(shots + i, value)
            monitor.write_byte(game.address('field', 'shot_count'), 2)
            stop(game.labels['play_frame'])
            base = game.read(monitor, 'cs_display') * 24

            def item(name, index):
                return monitor.memory(game.address(name) + base + index, 1)[0]

            ptr = item('cs_ptr', slot)
            assert item('cs_ptr', 7) == 90 and item('cs_y', 7) == 57
            assert item('cs_x', slot) == ((72 + x) & 255) and item('cs_y', slot) == 34
            assert bool(item('cs_msb', 7) & (1 << slot)) == (x >= 184)
            assert not item('cs_multi', 7) & (1 << slot)
            assert item('cs_col', slot) == 7
            shifted = bytes(3 * (y - 15)) + art
            assert monitor.memory(0x4000 + ptr * 64, 63) == shifted[:63]
            assert not any(shifted[63:])
            assert monitor.memory(shots, len(pair)) == pair
            game.check_clock(monitor)
    assert game.read(monitor, 'perch_shots') == before + 28
    assert game.read(monitor, 'shortened_shots') == shortened


def check_door_priority(monitor, stop, game):
    """Open both pairs while moon and candle patches are still in flight."""

    def patch(command):
        table = 0x6000 + int.from_bytes(monitor.memory(0x806A, 2), 'little')
        address = 0x6000 + int.from_bytes(monitor.memory(table + 2 * command, 2), 'little')
        size = monitor.memory(address, 1)[0]
        assert size
        cells = monitor.memory(address + 1, 3 * size)
        return [
            (lo + (attr & 3) * 256, tile, attr >> 2)
            for lo, attr, tile in struct.iter_unpack('BBB', cells)
        ]

    def visible(records):
        screen = monitor.memory(0x4400, 1000)
        ink = monitor.memory(0xD800, 1000)
        return all(screen[cell] == glyph and (ink[cell] & 15) == c for cell, glyph, c in records)

    def set_field(field, value):
        monitor.write_byte(game.address('field', field), value)

    at = game.labels['play_frame']
    stop(game.labels['video_frame'])
    set_field('state', 7)  # Hold the actors still while the IRQ and painter run.
    set_field('moon', 4)
    set_field('dirty', 32)
    stop(at, 30)
    assert visible(patch(6))
    set_field('moon', 1)
    set_field('dirty', 32)
    set_field('wick', 3)
    set_field('lamps_dirty', 1)
    monitor.advance(at)
    assert game.read(monitor, 'left_to_paint') > 0
    for i, command in enumerate((12, 15)):
        pair = game.address('doors') + 4 * i
        monitor.write_byte(pair, 1 + 128 * i)
        monitor.write_byte(pair + 2, command)
    set_field('doors_dirty', 3)
    for elapsed in range(1, 4):
        monitor.advance(at)
        if visible(patch(12)) and visible(patch(15)):
            break
    else:
        raise AssertionError('The moon or candle blocked a door update')
    stop(at, 30)
    assert all(visible(patch(n)) for n in (3, 10, 12, 15))
    game.check_clock(monitor)
    return elapsed


def check_charged_gate(monitor, stop, game):
    """The first maze has a colour-0 gate at (12, 13). Cross a cell mid-frame."""
    assert monitor.memory(0x7C00 + 13 * 32 + 12, 1) == bytes([2])
    for key in ('tongue', 'pull'):
        monitor.write_byte(game.address('foes', key), 0)
    monitor.write_byte(game.address('foes', 'clock'), 4)
    for i in range(9):
        monitor.write_byte(game.address('foes', 'flags') + i, 0)
    shots = game.address('shots')
    for color in (0, 1):
        for key, value in (
            ('state', 1),
            ('power', 1),
            ('sword', 2),
            ('shot_count', 1),
            ('color', color),
            ('tick', 1),
        ):
            monitor.write_byte(game.address('field', key), value)
        for i, value in enumerate(bytes([79, 104, 0, 2, 53]) + bytes(10)):
            monitor.write_byte(shots + i, value)
        stop(game.labels['play_frame'])
        shot = monitor.memory(shots, 5)
        # One pixel to align X=80. A second pixel would put the right edge
        # of this 16-pixel shot at X=96, the start of the gate.
        assert (shot[0], shot[4]) == ((80, 0) if color else (81, 51)), (color, shot)
        assert game.value(monitor, 'field', 'shot_count') == 1 - color
        game.check_clock(monitor)


def check_maze_colors(args):
    """Dark floors, red hair and a red switch in every state of the maze."""
    game = Symbols(args.build, 'game')
    direct = args.loader == 'kernal'
    title = None if direct else Symbols(args.build, 'title')
    entry = 'game' if direct else 'monster-bash'
    with vice_session(args, args.output / 'maze-colors', entry) as (monitor, stop):
        at = start_game(monitor, stop, game, title, 3)
        for i in range(9):
            monitor.write_byte(game.address('foes', 'flags') + i, 0)
        blank = monitor.memory(0x4400 + 195, 2)
        for glyph in blank:
            assert not any(monitor.memory(0x6000 + glyph * 8, 8)), ('Panel space', glyph)
        for color, x, y in ((1, 2, 27), (2, 13, 27), (0, 1, 15)):
            # Step on a real switch, then stand on open floor.
            for column, row, frames in ((x, y, 12), (6, 27, 4)):
                monitor.write_byte(game.address('hero', 'x'), column * 8)
                monitor.write_byte(game.address('hero', 'y'), row * 8)
                stop(at, frames)
            assert game.value(monitor, 'field', 'color') == color
            floor = monitor.memory(0xD800 + 23 * 40 + 14, 1)[0] & 15
            assert floor == (6, 5, 2)[color], (color, floor)
            hair = monitor.memory(game.address('sc') + 2, 1)[0]
            assert hair == 2, ('Hair changed colour', color, hair)
            display = monitor.command(0x84, b'\x01\x00')  # VIC, indexed pixels
            header_size, width, _, left, top = struct.unpack_from('<I4H', display)
            start = header_size + 8 + (top + 23 * 8) * width + left
            lit = sum(
                display[start + 14 * 8 + row * width + x] & 15 != 0
                for row in range(8)
                for x in range(8)
            )
            assert 0 < lit <= 32, ('Floor too bright', color, lit)
            pixel = display[start + 8 * width + 20 * 8] & 15
            assert pixel == 2, ('Red switch centre', color, pixel)
    return {'maze_colors': 3}


def check_missing_house(monitor, stop, game):
    """A missing read must not accept even a matching stale header."""
    monitor.write_byte(game.address('field', 'state'), 6)
    stop(game.labels['load_house'])
    assert game.value(monitor, 'session', 'house') == 1
    for i, value in enumerate(b'MBH\x01'):
        monitor.write_byte(0x8000 + i, value)
    write = re.search(r'^([0-9a-f]{4}) : .*STA .*\(load_error ', game.assembly, re.M)
    assert write
    original = monitor.memory(0x019C, 1)[0]
    monitor.write_byte(0x019C, 0x60)  # Return immediately from this one indexed load.
    try:
        monitor.checkpoint(game.labels['run_field'])
        stop(int(write[1], 16) + 3)
        assert game.read(monitor, 'load_error') == 1
        assert monitor.memory(0x8000, 4) == b'\x00BH\x01'
    finally:
        monitor.write_byte(0x019C, original)


def check_credits(monitor, loader='sparkle'):
    rows = {
        2: 'CREDITS',
        6: 'ORIGINAL ARCADE GAME',
        7: 'DESIGN AND PROGRAMMING',
        8: 'STEVE HANAWA',
        10: '(C) SEGA 1982',
        17: 'BUILT WITH OSCAR64',
        22: 'PRESS FIRE TO START',
    }
    if loader == 'sparkle':
        rows[15] = 'SPARKLE LOADER BY SPARTA/OMG'
    else:
        rows[14] = 'KERNAL DISK LOADER'
        rows[15] = 'EXOMIZER BY MAGNUS LIND'
    screen = monitor.memory(0x4400, 1000)
    font = monitor.memory(0x6000, 2048)
    for y in range(25):
        line = rows.get(y, '')
        codes = bytes(ord(c) - 32 for c in line)
        x = (40 - len(line)) // 2
        expected = bytes(x) + codes + bytes(40 - x - len(line))
        assert screen[40 * y : 40 * (y + 1)] == expected, ('Credits row', y, line)
        for char, code in zip(line, codes):
            if char != ' ':
                assert any(font[8 * code : 8 * (code + 1)]), ('Missing glyph', char)


def title_start(monitor, stop, title, game, loader):
    monitor.joystick(16)
    irq = title.labels['screen_irq']
    stop(irq, 125)
    assert title.read(monitor, 'title_ready') == 165, 'Title startup stalled'
    assert title.read(monitor, 'title_page') == 0, 'Held FIRE skipped the title'

    def select(mask, expected):
        monitor.joystick(mask)
        stop(irq, 5)
        monitor.joystick(0)
        stop(irq, 4)
        assert title.read(monitor, 'title_page') == expected, ('Menu', mask, expected)

    select(8, 1)
    select(4, 0)
    select(1, 3)
    check_credits(monitor, loader)
    select(8, 0)
    # Let the title, controls and credits cycle without any input.
    for expected in (1, 3, 0):
        stop(irq, 500)
        assert title.read(monitor, 'title_page') == expected, ('Attract mode', expected)
        if expected == 3:
            check_credits(monitor, loader)
    select(1, 3)
    load_from_title(monitor, stop, title, game)
    return start_game(monitor, stop, game)


def check_blade(monitor, game, at, frames):
    """Update all four glyphs after the VIC has fetched both rows."""
    blade = game.labels['draw_blade']
    first_cell = int.from_bytes(monitor.memory(0x8000 + 56, 2), 'little')
    past = 51 + (first_cell // 40 + 2) * 8
    point = monitor.checkpoint(blade)
    lines = []
    for _ in range(frames):
        while monitor.advance() == blade:
            line, cycle = monitor.raster_position()
            assert past <= line < 224, (line, cycle, past)
            lines.append(line)
        assert monitor.stopped == at, hex(monitor.stopped)
    monitor.command(0x13, point.to_bytes(4, 'little'))
    if frames >= 30:
        assert lines, 'Expected a sword animation'
    return len(lines)


def run(args, house, ntsc=False):
    game = Symbols(args.build, 'game')
    title = Symbols(args.build, 'title')
    name = 'ntsc' if ntsc else f'house-{house}'
    direct = house if args.loader == 'kernal' and house > 1 else 0
    entry = 'game' if direct else 'monster-bash'
    with vice_session(args, args.output / name, entry, ntsc=ntsc) as (monitor, stop):
        if house == 1 and not ntsc:
            at = title_start(monitor, stop, title, game, args.loader)
        else:
            at = start_game(monitor, stop, game, None if direct else title, house)
        assert game.state(monitor, 'session', 'score', 8) == bytes([0, 0, 0, 3, 0, 0, 1, house])
        if ntsc:
            stop(at, 24)
            check_ntsc_roof(monitor, at)
            return {'house': 1, 'vic_model': '6567', 'frames': 120}
        before = game.check_clock(monitor)
        sid = game.read(monitor, 'sound_frames')
        blade_updates = check_blade(monitor, game, at, args.frames)
        frames = (game.check_clock(monitor) - before) & 65535
        ticks = (game.read(monitor, 'sound_frames') - sid) & 65535
        assert frames == ticks == args.frames, (house, frames, ticks)
        assert any(monitor.memory(0xD400, 2)), 'SID frequency stayed zero'
        if house == 1:
            check_pressure(monitor, stop, game)
            check_paired_shots(monitor, stop, game)
            check_perch_shots(monitor, stop, game)
        else:
            check_raster_seam(monitor, game, stop)
            stop(at)
            game.check_clock(monitor)
        report = {
            'house': house,
            'frames': frames,
            'audio_frames': ticks,
            'blade_updates': blade_updates,
        }
        if house == 2:
            report['door_frames'] = check_door_priority(monitor, stop, game)
        if house == 3:
            check_charged_gate(monitor, stop, game)
        if house == 3 and args.loader == 'sparkle':
            check_missing_house(monitor, stop, game)
            report['missing_read_detected'] = True
        return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vice', default='x64sc')
    parser.add_argument('--loader', choices=('sparkle', 'kernal'), default='sparkle')
    parser.add_argument('--build', type=Path, default=ROOT / 'build/release')
    parser.add_argument('--output', type=Path, default=ROOT / 'build/smoke')
    parser.add_argument('--frames', type=int, default=450)
    args = parser.parse_args()
    args.build = args.build.resolve()
    results = [run(args, house) for house in (1, 2, 3)]
    results.append(check_maze_colors(args))
    if args.loader == 'sparkle':
        results.append(run(args, 1, ntsc=True))
    report = json.dumps({'status': 'PASS', 'runs': results}, indent=2) + '\n'
    (args.output / 'report.json').write_text(report)
    print(report, end='')


if __name__ == '__main__':
    main()
