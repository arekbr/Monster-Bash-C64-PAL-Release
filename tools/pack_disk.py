#!/usr/bin/env python3
"""Build a plain DOS disk. Read both programs and all three data files back."""

import argparse
import subprocess
import tempfile
from pathlib import Path

from payloads import houses


def c1541(binary, *commands):
    result = subprocess.run(
        [binary, *commands], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
    )
    if result.returncode:
        raise RuntimeError(result.stdout)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--directory', type=Path, required=True)
    parser.add_argument('--c1541', default='c1541')
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    directory = args.directory.resolve()
    target = directory / 'monster-bash.d64'
    with tempfile.TemporaryDirectory(prefix='disk-', dir=directory) as tmp:
        work = Path(tmp)
        payloads = [('monster-bash', directory / 'title.prg'), ('game', directory / 'game.prg')]
        for _, path in payloads:
            data = path.read_bytes()
            if data[:2] != b'\x01\x08' or len(data) + 0x7FF > 0xD000:
                raise ValueError(f'Unsafe KERNAL load range in {path}')
        payloads.extend(houses(directory, work))
        disk = target if args.check else work / target.name
        if not args.check:
            cmd = ['-format', 'monster bash,mb', 'd64', disk]
            for name, path in payloads:
                # Lowercase on the host produces the PETSCII expected by SETNAM.
                cmd.extend(['-write', path, name])
            c1541(args.c1541, *cmd)
        for name, path in payloads:
            copy = work / ('read-' + path.name)
            c1541(args.c1541, '-attach', disk, '-read', name, copy)
            if copy.read_bytes() != path.read_bytes():
                raise ValueError(f'Disk readback differs for {name}')
        if not args.check:
            disk.replace(target)
    print(f'{target} verified, two programs and three data files')


if __name__ == '__main__':
    main()
