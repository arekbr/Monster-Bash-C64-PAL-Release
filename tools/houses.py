#!/usr/bin/env python3
"""Build indexed house data from the verified resource set. No code or saved game state."""

import argparse
import re
import struct
from pathlib import Path

from cemetery import compile_maze

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / 'assets'
BASE = 0x6000
END = 0x9800


def body(header, name):
    found = re.search(r'\b' + name + r'(?:\[\w*\])+\s*=\s*\{(.*?)\};', header, re.S)
    if not found:
        raise ValueError(f'No array {name}')
    return re.sub(r'/\*.*?\*/', '', found[1], flags=re.S)


def array(header, name):
    return [int(word, 0) for word in re.findall(r'0x[\da-fA-F]+|\d+', body(header, name))]


def words(values):
    return struct.pack(f'<{len(values)}H', *values)


def rectangles(grid, header, name):
    for group in re.findall(r'\{([^}]+)\}', body(header, name)):
        fields = group.split(',')
        mode, w, h, x, y = map(int, fields[:5])
        data = array(header, fields[5])
        assert mode in (0, 1, 10) and len(data) == (1 if mode else w * h), group
        for row in range(h):
            for col in range(w):
                value = data[0 if mode else row * w + col]
                if value < 5 and y + row < 30:
                    grid[(y + row) * 32 + x + col] = value


def navigation(number):
    # The low seven bits address graph exits. Bit 7 is a shot barrier.
    # Cemetery cells directly encode the wall/colour used by all actors.
    grid = bytearray(1024)
    if number == 1:
        nav = (ASSETS / 'house-navigation.h').read_text()
        xs, ys = (array(nav, 'node_' + key) for key in ('x', 'y'))
        exits = [array(nav, 'node_' + key) for key in ('right', 'up', 'left', 'down')]
        bits = array((ASSETS / 'projectile-assets.h').read_text(), 'projectile_barrier_bits')
        for bit in range(28 * 30):
            if bits[bit >> 3] & (1 << (bit & 7)):
                grid[(bit // 28) * 32 + bit % 28] = 128
    else:
        nav = (ASSETS / f'fg-scene{number}.h').read_text()
        rectangles(grid, nav, f'fg_scene{number}_rects')
        if number == 3:
            intro = (ASSETS / 'fg-scene3-intro-pal.h').read_text()
            grids = []
            for name in ('intro', 'round1', 'round2'):
                cells = grid.copy()
                rectangles(cells, intro, f'fg_scene3_{name}_post')
                grids.append(cells)
            return grids[0], grids
        grid = bytearray(128 if v == 1 else 0 for v in grid)
        nav = (ASSETS / 'fg-player-scene2.h').read_text()
        xs, ys = (array(nav, 'fg_player2_' + key) for key in ('x', 'y'))
        flat = array(nav, 'fg_player2_exits')
        exits = [flat[k * len(xs) : (k + 1) * len(xs)] for k in range(4)]
    for i, (x, y) in enumerate(zip(xs, ys)):
        grid[32 * y + x] |= i + 1
    return grid, [bytes([v for row in zip(*exits) for v in row])]


def palette_patches(header):
    pairs = array(header, 'char_stage_bg_pairs')
    commands = {}
    for entry in re.findall(r'\{([^}]+)\}', body(header, 'char_stage_bg_patches')):
        c, group, packed, idx = entry.split(',')
        cells = array(header, f'char_stage_bg_cells_{group}')
        data = array(header, idx)
        if int(packed):
            data = [v for n, v in zip(data[::2], data[1::2]) for _ in range(n)]
        assert len(cells) == len(data)
        commands.setdefault(int(c), {}).update(
            {cell: tuple(pairs[v * 2 : v * 2 + 2]) for cell, v in zip(cells, data)}
        )
    return commands


FLOOR = bytes([0x88, 0x22] * 4)


def darken_maze(charset, screen, colors, commands):
    """Dim the floor with black pixels and give every gate its own colour.

    The arcade floor is far darker than C64 red or green, so the red hair
    stands out. Colour RAM only offers inks 0-7 here, hence the pattern.
    """
    # Glyph 160 is the blank space of the status panel.
    solid, gates = 161, 162
    assert not any(charset[solid * 8 : (gates + 4) * 8])
    charset[solid * 8 : solid * 8 + 8] = b'\xff' * 8
    # Sky and moon cells keep the solid glyph.
    for cell in range(1000):
        if screen[cell] == 1 and colors[cell] == 3:
            screen[cell] = solid
    for op, patch in commands.items():
        if op not in (7, 8, 9):
            for cell, (glyph, ink) in patch.items():
                if glyph == 1:
                    patch[cell] = solid, ink
    charset[8:16] = FLOOR
    # Two upright and two level halves. Keep the lit pixels as one ink.
    for i, glyph in enumerate((63, 64, 65, 66)):
        for row, value in enumerate(charset[glyph * 8 : glyph * 8 + 8]):
            charset[(gates + i) * 8 + row] = sum(
                3 << bit for bit in (0, 2, 4, 6) if (value >> bit) & 3 >= 2
            )
    for op in (7, 8, 9):
        for cell, (glyph, _) in commands[op].items():
            closed = [k for k in (7, 8, 9) if commands[k][cell][0] != 1]
            if glyph == 1 or len(closed) != 2:
                continue
            ink = (6, 5, 2)[({7, 8, 9} - set(closed)).pop() - 7]

            def same(other):
                return other in commands[op] and all(
                    (commands[k][other][0] == 1) == (k not in closed) for k in (7, 8, 9)
                )

            part = (0 if same(cell + 40) else 1) if same(cell + 40) or same(cell - 40) else (
                2 if same(cell + 1) else 3
            )
            commands[op][cell] = gates + part, ink
    # Dim the floor pixels in multicolour tiles too. The switches stay bright.
    variants = {}
    for op, floor in zip((7, 8, 9), (14, 13, 10)):
        for cell, (glyph, ink) in commands[op].items():
            if ink & 7 != floor & 7 or glyph in (1, 42, 43, 48, 49):
                continue
            key = glyph, ink & 8
            if key not in variants:
                variants[key] = slot = gates + 4 + len(variants)
                assert slot < 176 and not any(charset[slot * 8 : slot * 8 + 8])
                for row, value in enumerate(charset[glyph * 8 : glyph * 8 + 8]):
                    if not ink & 8:
                        charset[slot * 8 + row] = value & FLOOR[row]
                        continue
                    lit = 0x33 if row & 1 else 0xCC
                    for bit in (0, 2, 4, 6):
                        if (value >> bit) & 3 == 3 and not (lit >> bit) & 3:
                            value &= ~(3 << bit)
                    charset[slot * 8 + row] = value
            commands[op][cell] = variants[key], ink


def load(number):
    first = number == 1
    folder = ROOT / 'build' / ('char-game' if first else f'char-stages/{number}')
    header = (folder / ('char-game-assets.h' if first else 'stage-assets.h')).read_text()
    charset = bytearray((folder / 'charset.bin').read_bytes())
    sprites = bytearray((folder / 'actor-sprites.bin').read_bytes()[: 40 * 64])
    if first:
        # VIC pointers 182..195 hold the vertical mark at offsets 1..14.
        # Its last painted row is 6. The roof's DMA ends after row 20.
        sprites[22 * 64 :] = bytes(18 * 64)
        vertical = (ASSETS / 'projectile-sprites.bin').read_bytes()[64 : 64 + 21]
        for offset in range(1, 15):
            pos = (21 + offset) * 64 + offset * 3
            sprites[pos : pos + len(vertical)] = vertical
        screen = (folder / 'screen.bin').read_bytes()
        colors = (folder / 'color.bin').read_bytes()
        commands = {}
        ends = array(header, 'char_room_offsets')
        cells = array(header, 'char_room_cells')
        for i in range(5):
            for state, tag in enumerate(('off', 'on')):
                glyph = array(header, f'char_room_{tag}_glyphs')
                ink = array(header, f'char_room_{tag}_colors')
                commands[2 * i + state] = {
                    cells[j]: (glyph[j], ink[j]) for j in range(ends[i], ends[i + 1])
                }
    else:
        screen = bytes(array(header, 'char_stage_screen'))
        colors = bytes(
            v for p in array(header, 'char_stage_packed_colors') for v in (p & 15, p >> 4)
        )
        commands = palette_patches((folder / 'bg-patches.h').read_text())
        if number == 3:
            # The supplied bottom switch has a grey centre. Reuse the round
            # switch glyphs with red ink, as on the arcade screen.
            screen, colors = bytearray(screen), bytearray(colors)
            for cell, glyph in ((939, 42), (940, 43), (979, 48), (980, 49)):
                assert 55 <= screen[cell] <= 58
                screen[cell], colors[cell] = glyph, 10
                for patch in commands.values():
                    if cell in patch:
                        patch[cell] = glyph, 10
    if number == 3:
        darken_maze(charset, screen, colors, commands)
    assert len(charset) == 2048 and len(screen) == len(colors) == 1000
    return folder, header, charset, sprites, bytearray(screen), bytearray(colors), commands


def masks(number, folder):
    """Match the visible pose IDs to the supplied one-bit contact planes."""
    entries = {}
    if number == 1:
        raw = (ASSETS / 'enemy-masks.bin').read_bytes()
        offset = 0
        for frame in range(15):
            height = 24 if frame < 7 else 16
            key = frame * 2 if frame < 7 else frame + 7
            length = height * 2
            entries[key] = (
                16,
                height,
                bytes(
                    a | b
                    for a, b in zip(
                        raw[offset : offset + length], raw[offset + length : offset + 2 * length]
                    )
                ),
            )
            offset += length * 2
        assert offset == len(raw)
    else:
        mask = (folder / 'hit-masks.h').read_text()
        data = bytes(array(mask, 'char_stage_hit_bits'))
        layouts = re.findall(r'char_stage_hit_bits\+(\d+),(\d+)', mask)
        poses = re.findall(
            r'\{([^{}]+)\}', body((folder / 'frame-lookup.h').read_text(), 'char_stage_frame_map')
        )
        assert len(layouts) == len(poses)
        for i, pose in enumerate(poses):
            values = pose.split(',')
            width, height, pointer = int(values[2]), int(values[3]), int(values[9])
            if not 160 <= pointer < 200 or int(values[7]):
                continue
            offset, stride = map(int, layouts[i])
            entries[pointer - 160] = (width, height, data[offset : offset + height * stride])
    return entries


def common_masks():
    # 16 walk poses, 8 fire poses and two pickups. Collapse the two source
    # planes once at build time instead of checking each plane at runtime.
    a = (ASSETS / 'interactions.h').read_text()
    b = (ASSETS / 'firing-masks.h').read_text()
    plane = array(a, 'player_masks') + array(b, 'firing_masks')
    plane += array(a, 'sword_mask') + array(a, 'candle_mask')
    assert len(plane) == 26 * 32
    return words(
        [plane[i] | plane[i + 16] for i in range(len(plane)) if not i & 16]
        + array((ASSETS / 'projectile-assets.h').read_text(), 'projectile_masks')
    )


def moving_frames(folder, prefix):
    table = (folder / 'frame-lookup.h').read_text()
    frames = re.findall(r'\{([^{}]+)\}', body(table, 'char_stage_frame_map'))
    return {
        int(f.split(',')[0].split('+')[1]): int(f.split(',')[9]) - 160
        for f in frames
        if f.startswith(prefix + '+')
    }


def shot_overlap():
    """For each orientation pair and Y offset store all matching X offsets."""
    masks = array((ASSETS / 'projectile-assets.h').read_text(), 'projectile_masks')
    values = []
    for left in (masks[:8], masks[16:24]):
        for right in (masks[:8], masks[16:24]):
            for dy in range(-7, 9):
                values.append(
                    sum(
                        1 << dx
                        for dx in range(8)
                        if any(
                            0 <= y - dy < 8 and (row >> dx) & right[y - dy]
                            for y, row in enumerate(left)
                        )
                    )
                )
    return 'static const byte shot_overlap[64] = {' + ','.join(map(str, values)) + '};\n'


def paired_shots():
    """Two horizontal rows or one vertical column per possible spacing."""
    sprite = (ASSETS / 'projectile-sprites.bin').read_bytes()
    data = bytearray()
    for gap in range(17):
        for start in (18, 21):
            row = int.from_bytes(sprite[start : start + 3], 'big')
            data.extend((row | (row >> gap)).to_bytes(3, 'big'))
    vertical = sprite[64:128:3]
    column = [
        vertical[row] | (vertical[row - gap] if row >= gap else 0)
        for row in range(1, 20)
        for gap in range(14)
    ]
    return (
        '#ifndef MB_HOST\nstatic const byte horizontal_pairs[102] = {'
        + ','.join(map(str, data))
        + '};\nstatic const byte vertical_pairs[266] = {'
        + ','.join(map(str, column))
        + '};\n#endif\n'
    )


def walk_frames():
    """Follow descriptor -> verified unpack window -> hardware pointer."""
    w = (ASSETS / 'fg-wolf-handler.h').read_text()
    packed = moving_frames(ROOT / 'build/char-stages/2', 'fg_wolf_frame_packed')
    pointers = array(w, 'fg_wolf_frame_pointers')
    offsets = array(w, 'fg_wolf_frame_offsets')
    assert len(pointers) == len(offsets)
    wolf = {a: packed[b] for a, b in zip(pointers, offsets)}
    raw = array(w, 'fg_wolf_walk_frames')
    walking = [wolf[lo + 256 * hi] for lo, hi in zip(raw[::2], raw[1::2])]
    table = moving_frames(ROOT / 'build/char-stages/3', 'fg_scene3_pal_packed')
    a = (ASSETS / 'fg-spider-respawn-pal.h').read_text()
    b = (ASSETS / 'fg-scene3-tongue-pal.h').read_text()
    c = (ASSETS / 'fg-spider-death-pal.h').read_text()
    spiders = [table[n] for n in array(a, 'fg_spider_respawn_offsets')]
    boss = [table[n] for n in array(b, 'fg_scene3_tongue_offsets')[:8]]
    death = {table[n] for n in array(c, 'fg_spider_death_offsets')}
    assert death == {24}

    def pairs(values, order):
        assert len(values) == 8 and all(values[i] + 1 == values[i + 1] for i in range(0, 8, 2))
        return [values[i * 2] for i in order]

    # The source direction bytes have three different orders. Runtime: R,U,L,D.
    return [
        ('wolf_walk', pairs(walking, [0, 1, 2, 3])),
        ('spider_walk', pairs(spiders, [1, 0, 2, 3])),
        ('boss_walk', pairs(boss, [1, 0, 2, 3])),
    ]


def actor_poses():
    return ''.join(
        f'static const byte {name}[4] = {{' + ','.join(map(str, row)) + '};\n'
        for name, row in walk_frames()
    )


def maze_contacts(sprites, frames):
    """Reuse the cemetery's empty sprite slots for aligned enemy contacts.

    All 16 walking poses move by two pixels. For each pair, the even offsets
    that hit on a shared row or column form a contiguous range from zero.
    Check that property against the masks before storing the two end points.
    """
    base = 41 * 64
    table = 44 * 64
    assert not any(sprites[base : table + 256])
    poses = sorted(
        p + phase
        for name, row in walk_frames()
        if name != 'wolf_walk'
        for p in row
        for phase in (0, 1)
    )
    assert len(set(poses)) == len(poses) == 16 and max(poses) < 32
    rows = []
    for i, pose in enumerate(poses):
        w, h, raw = frames[pose]
        assert w == h == 16
        rows.append(struct.unpack('<16H', raw))
        sprites[base + pose] = i << 4
        sprites[base + 32 + pose] = i

    def extent(a, b, vertical):
        hits = []
        for delta in range(0, 16, 2):
            x, y = (0, delta) if vertical else (delta, 0)
            if any(u & (v << x) for u, v in zip(a[y:], b)):
                hits.append(delta)
        assert hits and hits == list(range(0, hits[-1] + 1, 2))
        return hits[-1]

    for i, a in enumerate(rows):
        for j, b in enumerate(rows):
            sprites[table + i * 16 + j] = extent(a, b, False) | (extent(a, b, True) << 4)


def cloud_frames():
    """Pack the supplied clips for the edges and the first house roof.
    The other roofs have higher VIC priority and mask the full cloud.
    """
    base = ROOT / 'build/char-game'
    slots = array((base / 'cloud-frame-map.h').read_text(), 'char_cloud_frame')
    bank = (base / 'cloud-sprites-low.bin').read_bytes().ljust(80 * 64, b'\0')
    bank += (base / 'actor-sprites.bin').read_bytes()
    assert len(slots) == 125 and slots[12] == 222
    frames = []
    for slot in range(210, 260):
        p = (slot if slot < 256 else slot - 176) - 80
        s = bank[p * 64 : p * 64 + 64]
        assert len(s) == 64 and not any(s[36:63])
        frames.append(s[:36])
    assert len(set(frames)) == len(frames) and not any(frames[0])
    indices = bytes(s - 210 if s >= 210 else s - 34 for s in slots)
    return indices + b''.join(frames)


def score_parts(header):
    """Four six-pixel digits fit three cells. Cache both halves of each cell."""
    raw = array(header, 'char_score_font') + [0] * 8
    return bytes(
        ((v << shift) if shift >= 0 else (v >> -shift)) & 255
        for shift in (0, -6, 2, -4, 4, -2)
        for v in raw
    )


def still_actors(n, charset, screen, colors, sprites):
    """Move stationary graphics to 8x8 cells, leaving the actor masks intact."""

    def install(slot, rows):
        assert slot not in screen and not any(charset[8 * slot : 8 * slot + 8])
        charset[8 * slot : 8 * slot + 8] = bytes(rows)

    def row(source, pens, bg=0):
        result = 0
        for bit in (6, 4, 2, 0):
            ink = (source >> bit) & 3
            value = pens[ink] if ink else (bg >> bit) & 3
            result |= value << bit
        return result

    if n == 1:
        for i, base in enumerate((455, 252, 463)):
            for part, cell in enumerate((base, base + 1, base + 40, base + 41)):
                rows = []
                for k in range(8):
                    pixels = charset[screen[cell] * 8 + k]
                    bg = sum(
                        (colors[cell] == 3 and 1 or 2) << j
                        for j in (0, 2, 4, 6)
                        if pixels & (3 << j)
                    )
                    source = sprites[20 * 64 + (k + (part // 2) * 8) * 3 + (part & 1)]
                    rows.append(row(source, (0, 1, 3, 0), bg))
                install(226 + i * 4 + part, rows)
    else:
        if n == 3:
            # One slot per shape, shared by every segment of the tongue.
            for i in range(6):
                first = (15 + i) * 64
                install(84 + i, [row(v, (0, 3, 3, 3)) for v in sprites[first : first + 24 : 3]])
        frames = (44, 45, 46, 47, 43) if n == 2 else (27, 28, 29, 30, 8)
        for stage, frame in enumerate(frames):
            for part in range(4):
                first = frame * 64 + (part // 2) * 24 + part % 2
                install(
                    226 + stage * 4 + part,
                    [row(v, (0, 2, 0, 3)) for v in sprites[first : first + 24 : 3]],
                )


def sword_phases(n, header, charset, screen, colors, commands):
    if n == 1:
        return bytes(array(header, 'char_sword_glyphs') + array(header, 'char_sword_colors'))
    cells = array(header, 'char_stage_sword_cells')
    mask = array(header, 'char_stage_sword_bits')
    glyphs = bytearray()
    inks = bytearray()
    for color in range(3) if n == 3 else range(1):
        patch = commands[7 + color] if n == 3 else {}
        for phase in range(3):
            for j, cell in enumerate(cells):
                glyph, ink = patch.get(cell, (screen[cell], colors[cell]))
                inks.append((ink | 8) if phase else ink)
                for k in range(8):
                    value = charset[glyph * 8 + k]
                    if phase:
                        if not (ink & 8):
                            value = sum(3 << p for p in (0, 2, 4, 6) if value & (3 << p))
                        bits = mask[j * 8 + k]
                        bits = sum(3 << p for p in (0, 2, 4, 6) if bits & (3 << p))
                        value = (value & ~bits) | (bits & (85 if phase == 2 else 170))
                    glyphs.append(value)
    if n == 2:
        assert list(glyphs[32:]) == array(header, 'char_stage_sword_fast')
    return glyphs + inks


def wolf_posts(table, rows):
    """$5209. Prefer a closer floor, then a smaller horizontal gap.
    The Z80 scan replaces an equal candidate with the later one.
    """
    posts = array(table, 'fg_wolf_posts')
    index = bytearray(6 * 32)
    orders = {}
    for y in rows:
        for x in range(1, 26):
            order = tuple(
                sorted(
                    range(8), key=lambda k: (abs(y - posts[2 * k + 1]), abs(x - posts[2 * k]), -k)
                )
            )
            index[32 * ((y - 5) // 4) + x] = orders.setdefault(order, 8 * len(orders))
    assert len(orders) == 12
    return bytes(posts) + index + b''.join(map(bytes, orders))


def make_house(n):
    folder, header, charset, sprites, screen, colors, commands = load(n)
    sword = sword_phases(n, header, charset, screen, colors, commands)
    grid, routes = navigation(n)
    meta = bytearray(272)
    meta[:4] = b'MBH' + bytes([n])
    # Player, boss, cloud start, lock and interval, sword Y, number of candles.
    meta[4:14] = bytes(
        [
            (48, 176, 104, 48, 16, 3, 3, 96, 5, 0),
            (24, 184, 104, 64, 32, 7, 3, 104, 1, 1),
            (16, 216, 184, 216, 176, 25, 4, 32, 1, 2),
        ][n - 1]
    )
    if n == 1:
        original = (folder / 'actor-sprites.bin').read_bytes()
        cloud = original[62 * 64 : 63 * 64]
        sprites.extend(cloud.ljust(11 * 64, b'\0'))
        sprites.extend((folder / 'top-moon-clean.bin').read_bytes().ljust(64, b'\0'))
        sprites.extend((ASSETS / 'roof-sprites.bin').read_bytes()[:192])
        meta[14:24] = bytes([3, 4, 0, 3, 56, 104, 152, 4, 4, 4])
        meta[24:34] = bytes([152, 64, 40, 104, 168, 56, 56, 176, 176, 176])
        meta[34:46] = bytes([2, 2, 3, 2, 3, 3, 2, 3, 4, 3, 3, 4])
        meta[46:51] = bytes([0] * 5)
        meta[51:56] = bytes(array((ASSETS / 'cloud-assets.h').read_text(), 'moon_colors'))
        candles = bytes(array(header, 'char_candle_glyphs') + array(header, 'char_candle_colors'))
        exits = routes[0]
    else:
        low = (folder / 'actor-sprites-low.bin').read_bytes()
        sprites.extend(low)
        sprites.extend((folder / 'actor-sprites-tail.bin').read_bytes())
        sprites.extend(low[512:576])
        sprites.extend((folder / 'top-sprites.bin').read_bytes())
        if n == 3:
            tomb = bytearray((ASSETS / 'death-sprites.bin').read_bytes()[-192:])
            for k in range(3):
                for row in range(21):
                    tomb[k * 64 + row * 3 + 2] = 0
            sprites[36 * 64 : 39 * 64] = tomb
        meta[14:24] = bytes(
            [11, 15, 50 if n == 2 else 198, 2]
            + array(header, 'char_stage_top_x')
            + [0]
            + array(header, 'char_stage_top_colors')
            + [0]
        )
        meta[24:34] = bytes(
            [88, 0, 0, 0, 0, 216, 0, 0, 0, 0] if n == 2 else [104, 0, 0, 0, 0, 144, 0, 0, 0, 0]
        )
        src = 'fg-scene2-environment.h' if n == 2 else 'fg-scene3-gameplay-pal.h'
        key = 'fg_scene2_population' if n == 2 else 'fg_game3_population'
        meta[34:46] = bytes(array((ASSETS / src).read_text(), key))
        meta[46:51] = bytes(array(header, 'char_stage_sky_colors')[1:])
        meta[51:56] = bytes(array(header, 'char_stage_moon_colors')[1:])
        candles = b''
        if n == 3:
            grid, exits = compile_maze(
                routes, screen, colors, commands, set(array(header, 'char_stage_sword_cells'))
            )
        else:
            exits = routes[0]
    still_actors(n, charset, screen, colors, sprites)
    assert len(sprites) <= 56 * 64
    sprites = sprites.ljust(56 * 64, b'\0')
    frames = masks(n, folder)
    if n == 3:
        maze_contacts(sprites, frames)
    meta[56:64] = words(array(header, 'char_sword_cells' if n == 1 else 'char_stage_sword_cells'))
    meta[64:84] = words(array(header, 'char_candle_cells') if n == 1 else [0] * 10)
    if n != 1:
        records = array((ASSETS / f'fg-scene{n}.h').read_text(), f'fg_scene{n}_records')
        for i in range(6 if n == 2 else 8):
            idx = (i + (8 if n == 2 else 7)) * 9
            meta[84 + i * 2 : 86 + i * 2] = bytes([records[idx + 1] * 8, records[idx + 2] * 8])
    packed = bytes(a | (b << 4) for a, b in zip(colors[::2], colors[1::2]))
    data = charset + sprites + screen.ljust(1024, b'\0') + packed.ljust(512, b'\0') + grid
    assert len(data) == 0x2000 and not data[-1]
    pool = bytearray()
    locations = {}

    def add(blob):
        blob = bytes(blob)
        if blob not in locations:
            locations[blob] = 0x2000 + len(meta) + len(pool)
            pool.extend(blob)
        return locations[blob]

    meta[100:106] = words([add(exits), add(sword), add(candles)])
    if n == 1:
        # The boss ignores intermediate player alignment nodes ($2125).
        ignored = {
            1,
            3,
            6,
            8,
            13,
            15,
            16,
            18,
            19,
            21,
            23,
            24,
            26,
            28,
            29,
            31,
            32,
            34,
            36,
            37,
            38,
            39,
            40,
            41,
            43,
            45,
            46,
            48,
            50,
            51,
            52,
            53,
            56,
            58,
            60,
            62,
        }
        meta[268:270] = words([add(bytes(i not in ignored for i in range(65)))])
    elif n == 2:
        for index, (file, key) in enumerate((('frank-motion', 'frank'), ('wolf-handler', 'wolf'))):
            table = (ASSETS / f'fg-{file}.h').read_text()
            rows, counts, columns, nodes = (
                array(table, f'fg_{key}_{name}') for name in ('rows', 'counts', 'columns', 'nodes')
            )
            graph = bytearray(24 * 32)
            pos = 0
            for y, count in zip(rows, counts):
                for _ in range(count):
                    graph[32 * (y - 4) + columns[pos]] = nodes[pos]
                    pos += 1
            assert pos == len(columns) == len(nodes)
            if key == 'wolf':
                graph.extend(wolf_posts(table, rows))
            meta[268 + 2 * index : 270 + 2 * index] = words([add(graph)])
    # Enemies in the same pose share the two-bit colour and mode table.
    for index, (w, h, bits) in frames.items():
        assert index < 40 and len(bits) == h * (2 if w <= 16 else 4)
        if w > 16:
            assert (n, w, h) == (2, 24, 8) and not any(bits[3::4])
            bits = b''.join(bits[k : k + 2] for x in (0, 2) for k in range(x, len(bits), 4))
        meta[108 + index] = w
        meta[148 + index] = h
        offset = add(bits)
        meta[188 + index] = offset & 255
        meta[228 + index] = offset >> 8
    groups = (
        [(2, 3, 4, 5, 6), (7, 8, 9, 10), (11, 12, 13), (14, 15, 16)]
        if n == 2
        else (
            [(2, 3, 4, 5, 6), (11, 12, 13, 14)]
            if n == 3
            else [(2 * i, 2 * i + 1) for i in range(5)]
        )
    )
    addresses = [0] * 17
    protected = set(array(header, 'char_candle_cells') if n == 1 else [937, 977] if n == 2 else [])
    protected.update(array(header, 'char_sword_cells' if n == 1 else 'char_stage_sword_cells'))
    occupied = set()
    for group in groups:
        keys = sorted(set(commands[group[0]]) - protected)
        # Suppress writes whose glyph and colour never vary.
        keys = [
            k for k in keys if len({commands[i][k] for i in group} | {(screen[k], colors[k])}) > 1
        ]
        assert 0 < len(keys) < 256
        if n == 2:
            # Door pairs interrupt moon/candle animation and fit one frame each.
            assert not occupied.intersection(keys)
            occupied.update(keys)
            if group[0] >= 11:
                assert len(keys) <= 12
        for op in group:
            run = bytearray([len(keys)])
            for cell in keys:
                glyph, color = commands[op][cell]
                run.extend((cell & 255, (cell >> 8) | (color << 2), glyph))
            addresses[op] = add(run)
    meta[106:108] = words([add(words(addresses))])
    data += meta + pool
    limit = 0x2D00 if n == 3 else END - BASE
    if len(data) > limit:
        raise ValueError(f'House {n} uses {len(data)} bytes, limit {limit}')
    return data


def check_sprite_extents():
    # The body merge path skips padding. The two regular marks have just
    # one byte of pixels per row. Refuse art that would be clipped.
    for name in ('player', 'firing'):
        art = (ASSETS / f'{name}-sprites.bin').read_bytes()
        assert all(not value or (i % 64 < 48 and i % 64 % 3 < 2) for i, value in enumerate(art))
    art = (ASSETS / 'projectile-sprites.bin').read_bytes()
    for i, rows in enumerate((range(6, 8), range(1, 7))):
        assert all(
            not value or (j % 3 == 0 and j // 3 in rows)
            for j, value in enumerate(art[i * 64 : (i + 1) * 64])
        )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    folder = parser.parse_args().directory
    folder.mkdir(exist_ok=True, parents=True)
    check_sprite_extents()
    for n in (1, 2, 3):
        data = make_house(n)
        print(f'House {n}: {len(data)} bytes, last address ${BASE + len(data) - 1:04x}')
        (folder / f'house{n}.bin').write_bytes(data)
    (folder / 'contacts.bin').write_bytes(common_masks())
    (folder / 'poses.h').write_text(actor_poses() + shot_overlap() + paired_shots())
    (folder / 'clouds.bin').write_bytes(cloud_frames())
    header = (ROOT / 'build/char-game/char-game-assets.h').read_text()
    (folder / 'score.bin').write_bytes(score_parts(header))


if __name__ == '__main__':
    main()
