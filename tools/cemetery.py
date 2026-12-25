"""Compile the three maze layouts and their colour variants.

Use the supplied C64 cemetery as a tile set. Collision rectangles select
open ground, masonry and coloured gates. Motifs such as the central crypt
and the switches use exactly the same glyphs as the first layout.
"""

from collections import Counter


def screen_cell(x, y):
    return (y - 4) * 40 + 6 + x


def tile_source(layout, x, y, grid):
    """Return coordinates of a matching tile in the supplied first layout."""
    if not layout or not (3 <= x <= 24 and 6 <= y <= 26):
        return x, y
    if 11 <= x <= 16 and 15 <= y - layout <= 20:
        return x, y - layout
    # Extra switch pair. Its two positions move with the maze.
    sy = 9 if layout == 1 else 12
    if sy <= y < sy + 2:
        for first, source in ((5 + layout, 25), (21 - layout, 1)):
            if first <= x < first + 2:
                return source + x - first, 15 + y - sy
    # Capstone above the opening of the second layout.
    if layout == 1 and y == 10 and 11 <= x <= 16:
        return (x - 9, 8) if 12 <= x <= 15 else (9, 8)
    pos = y * 32 + x
    kind = grid[pos]
    if not kind:
        return 3, 6
    if kind >= 2:
        if grid[pos - 32] == kind or grid[pos + 32] == kind:
            u, v = ((12, 13), (15, 6), (21, 19))[kind - 2]
            return u, v + int(grid[pos - 32] == kind)
        u, v = ((10, 8), (7, 8), (13, 8))[kind - 2]
        if layout == 2 and x == 4 and y in (11, 26):
            return 16, 26
        # The previous column can itself be the foot of a vertical gate.
        return u + int(grid[pos - 1] == kind and grid[pos - 33] != kind), v
    if x in (12, 15) and y in (6, 7, 8):
        if y == 6:
            return (12, 6) if x == 12 else (22, 25)
        return (12, 8) if y == (7 if layout == 1 else 8) else (12, 7)
    if y == 26 and grid[pos - 32] == 1:
        return 12, 8
    if y == 25 and grid[pos + 32] == 1:
        return (12, 7) if grid[pos - 32] == 1 else (22, 25)
    if y == 24 and x in (12, 15):
        return 12, 6
    if layout == 2 and y == 15:
        return 12, 8
    if layout == 2 and y == 14 and x in (8, 19):
        return (6, 11) if x == 8 else (4, 11)
    if grid[pos - 1] == 1:
        return (7, 15) if grid[pos + 1] == 1 else (8, 15)
    if grid[pos + 1] == 1:
        return 6, 15
    return 9, 8


def compile_maze(grids, screen, colors, commands, sword):
    """One byte describes a cell's appearance, walkability and gate rule.

    Three sets of indices share the normal tile and grid buffers plus one
    700-byte table. At house entry the selected set expands in place.
    """
    sources = {}
    indices = [bytearray() for _ in grids]
    records = bytearray()
    for level, grid in enumerate(grids):
        stats = Counter()
        for y in range(4, 29):
            for x in range(28):
                u, v = tile_source(level, x, y, grid)
                cell = screen_cell(u, v)
                kind = grid[y * 32 + x]
                assert kind == grids[0][v * 32 + u], (level, x, y, u, v, kind)
                original = (screen[cell], colors[cell])
                palettes = tuple(commands[k].get(cell, original) for k in (7, 8, 9))
                if palettes == ((1, 6), (1, 5), (1, 2)):
                    effect = 1
                elif cell not in sword and len(set(palettes)) > 1:
                    effect = 2
                else:
                    effect = 0
                if kind >= 2:
                    assert effect == 2
                    assert [tile == 1 for tile, ink in palettes] == [kind == i for i in (2, 3, 4)]
                if effect == 2:
                    # Front-load gate changes ahead of decorative wall tiles.
                    effect = 2 if kind >= 2 else 3
                if effect:
                    stats[effect, screen_cell(x, y) // 256] += 1
                entry = bytes([kind, effect] + [n for pair in palettes for n in pair])
                if entry not in sources:
                    sources[entry] = len(sources)
                    records.extend(entry)
                indices[level].append(sources[entry])
        for page in range(4):
            assert 0 < stats[1, page] <= 128
            assert 0 < stats[2, page] <= 32 and 0 < stats[3, page] <= 32
    assert len(records) <= 256 * 8
    grid = bytearray(grids[0])
    for y in range(25):
        offset = y * 28
        screen[y * 40 + 6 : y * 40 + 34] = indices[0][offset : offset + 28]
        grid[(y + 4) * 32 : (y + 4) * 32 + 28] = indices[1][offset : offset + 28]
    return grid, indices[2] + records
