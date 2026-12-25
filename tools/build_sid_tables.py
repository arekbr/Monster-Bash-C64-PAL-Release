#!/usr/bin/env python3
"""Expand the checked organ frequencies into three ready SID voices per note."""
import argparse
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]


def build(output):
    text = (ROOT / 'assets/fg-sound-assets.h').read_text()
    prom = [int(v) for v in re.search(r'fg_sound_prom\[\]=\{([^}]+)', text)[1].split(',')]
    source = text[text.index('fg_sound_sid_frequency'):]
    frequencies = [[int(v) for v in row.split(',')]
                   for row in re.findall(r'\{([0-9,]+)\}', source)]
    if len(prom) != 16 or len(frequencies) != 6 or any(len(row) != 13 for row in frequencies):
        raise ValueError('Unexpected source sound table dimensions')
    notes = bytearray(2048)
    limits = bytearray()
    for instrument, mask in enumerate(prom):
        feet = [foot for foot in range(6) if mask & (1 << foot)][:3]
        limits.append(len(feet) * 7)
        for voice, foot in enumerate(feet):
            for note, frequency in enumerate(frequencies[foot]):
                at = instrument * 128 + voice * 32 + note
                notes[at] = frequency & 255
                notes[at + 16] = frequency >> 8
    output.mkdir(parents=True, exist_ok=True)
    for name, data in {'sid-notes.bin': notes, 'sid-voices.bin': limits}.items():
        path = output / name
        if path.exists() and path.read_bytes() != data:
            raise ValueError('Refusing to replace a different resource: ' + str(path))
        path.write_bytes(data)
    print('16 instruments, 13 notes and up to three SID voices')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=ROOT / 'assets')
    build(parser.parse_args().output)
