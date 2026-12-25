#!/usr/bin/env python3
"""Build or verify a Sparkle 3.3 disk from the linked programs."""

import argparse
import shutil
import subprocess
import tempfile
from pathlib import Path

from payloads import houses

SCRIPT = Path(__file__).with_name('monster-bash.sls')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--directory', type=Path, required=True)
    parser.add_argument('--sparkle', default='sparkle')
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    directory = args.directory.resolve()
    disk = directory / 'monster-bash.d64'
    with tempfile.TemporaryDirectory(prefix='sparkle-', dir=directory) as temporary:
        work = Path(temporary)
        shutil.copyfile(SCRIPT, work / SCRIPT.name)
        for name in ('title', 'game'):
            prg = directory / f'{name}.raw.prg'
            data = prg.read_bytes()
            if data[:2] != b'\x01\x08' or not 0x080D < 0x0801 + len(data) - 2 <= 0xFFF0:
                raise ValueError(
                    f'Sparkle payload must load at $0801 and preserve the vectors: {prg}'
                )
            (work / prg.name).write_bytes(data)
        payloads = list(houses(directory, work))
        if len(payloads) != 3:
            raise ValueError('The disk script requires three houses')
        result = subprocess.run(
            [args.sparkle, str(work / SCRIPT.name)],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        print(result.stdout, end='')
        result.check_returncode()
        if 'Sparkle 3.3.' not in result.stdout:
            raise ValueError('Use SparkleCPP v3.3 to build this disk')
        built = work / disk.name
        if built.stat().st_size != 174848:
            raise ValueError('Expected a 35-track D64 image')
        if args.check:
            if built.read_bytes() != disk.read_bytes():
                raise ValueError(f'Sparkle disk differs from a fresh build: {disk}')
            print(f'{disk}: verified against a fresh build')
        else:
            built.replace(disk)


if __name__ == '__main__':
    main()
