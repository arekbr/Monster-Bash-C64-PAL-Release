#!/usr/bin/env python3
"""Build character resources from the original title logo and lightning tiles."""
import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def build(decoded, output):
    rom = (decoded / 'maincpu.bin').read_bytes()
    maps = (decoded / '1518a.bg-u22').read_bytes()
    low = (decoded / '1516.bg-u13').read_bytes()
    high = (decoded / '1517.bg-u8').read_bytes()
    font = bytearray((ROOT / 'build/char-game/charset.bin').read_bytes()[1280:1792])
    punctuation = {'.': [0, 0, 0, 0, 0, 48, 48, 0],
                   '!': [48, 48, 48, 48, 48, 0, 48, 0],
                   '-': [0, 0, 0, 120, 0, 0, 0, 0]}
    for character, glyph in punctuation.items():
        start = (ord(character) - 32) * 8
        font[start:start + 8] = bytes(glyph)
    glyphs = [bytes(font[i:i + 8]) for i in range(0, 512, 8)]

    def tile(pixels):
        data = bytearray()
        for row in pixels:
            value = 0
            for x in range(0, 8, 2):
                pair = row[x:x + 2]
                pen = 2 if 2 in pair else 1 if 1 in pair else 0
                value = (value << 2) | pen
            data.append(value)
        data = bytes(data)
        if data not in glyphs:
            glyphs.append(data)
        return glyphs.index(data)

    logo = bytearray()
    for n in range(96):
        pixels = []
        for y in range(8):
            row = []
            for x in range(8):
                pen = ((rom[0x8477 + n * 8 + x] >> y) & 1)
                pen |= ((rom[0x8777 + n * 8 + x] >> y) & 1) << 1
                row.append(2 if pen == 1 else 1 if pen == 2 else 0)
            pixels.append(row)
        logo.append(tile(pixels))
    lightning = bytearray(1000)
    for cy in range(25):
        for cx in range(28):
            pixels = []
            for dy in range(8):
                row = []
                for dx in range(8):
                    x, y = cx * 8 + dx, cy * 8 + dy + 24
                    code = maps[5 * 1024 + (x // 8) * 32 + 31 - y // 8]
                    offset = 2048 + code * 8 + (x & 7)
                    pen = ((low[offset] >> (y & 7)) & 1)
                    pen |= ((high[offset] >> (y & 7)) & 1) << 1
                    row.append(2 if pen else 0)
                pixels.append(row)
            lightning[cy * 40 + cx + 6] = tile(pixels)
    # main_title.c keeps the upper slots for lower-case lettering.
    if len(glyphs) > (ord('a') | 128):
        raise ValueError('The title overlaps the lower-case font')
    charset = b''.join(glyphs).ljust(2048, b'\0')
    output.mkdir(parents=True, exist_ok=True)
    for name, data in {'frontend-charset.bin': charset,
                       'frontend-logo.bin': logo,
                       'frontend-lightning.bin': lightning}.items():
        target = output / name
        if target.exists() and target.read_bytes() != data:
            raise ValueError('Refusing to replace a different resource: ' + str(target))
        target.write_bytes(data)
    print(f'{len(glyphs)} title characters')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--decoded', required=True, type=Path)
    parser.add_argument('--output', type=Path, default=ROOT / 'assets')
    args = parser.parse_args()
    build(args.decoded, args.output)
