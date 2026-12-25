"""Check the supplied D64 and prepare a player ZIP without rebuilding the game."""

import argparse
import sys
import zipfile
from hashlib import sha256
from pathlib import Path

DISK = 'monster-bash.d64'
RELEASE = Path('release')
BUILD = Path('build')


def files():
    image = (RELEASE / DISK).read_bytes()
    if len(image) != 174848:
        raise ValueError('Expected a 35-track disk image')
    digest = sha256(image).hexdigest()
    checksum = (RELEASE / 'SHA256SUMS').read_bytes()
    if checksum != f'{digest}  {DISK}\n'.encode('ascii'):
        raise ValueError('The D64 does not match release/SHA256SUMS')
    print(f'Verified {DISK} ({digest})')
    return {
        DISK: image,
        'PLAY.txt': (RELEASE / 'PLAY.txt').read_bytes(),
        'LICENSE-Sparkle.txt': Path('LICENSE-Sparkle.txt').read_bytes(),
        'GPL-3.0.txt': Path('licenses/GPL-3.0.txt').read_bytes(),
        'SHA256SUMS': checksum,
    }


def package(entries):
    BUILD.mkdir(exist_ok=True)
    target = BUILD / 'monster-bash.zip'
    # Sparkle already packs the programs. Store the files with fixed dates and modes.
    with zipfile.ZipFile(target, 'w') as archive:
        for name, data in entries.items():
            entry = zipfile.ZipInfo(name)
            entry.create_system = 3
            entry.external_attr = 0o100644 << 16
            archive.writestr(entry, data)
    with zipfile.ZipFile(target) as archive:
        if archive.namelist() != list(entries) or any(
            archive.read(name) != data for name, data in entries.items()
        ):
            raise ValueError('ZIP readback differs from the release files')
    print(f'Created {target}')


def play_copy(image):
    # The score saver writes to the disk. Keep the same copy between games.
    target = BUILD / 'play' / DISK
    target.parent.mkdir(parents=True, exist_ok=True)
    try:
        with target.open('xb') as disk:
            disk.write(image)
    except FileExistsError:
        if not target.is_file() or target.stat().st_size != len(image):
            raise ValueError(f'Check the existing play disk at {target}')
        if target.samefile(RELEASE / DISK):
            raise ValueError('The play disk must be a separate copy')
    print(f'Playing from {target}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group()
    action.add_argument('--zip', action='store_true', help='create build/monster-bash.zip')
    action.add_argument('--play-copy', action='store_true', help='prepare a writable play disk')
    args = parser.parse_args()
    try:
        entries = files()
        if args.zip:
            package(entries)
        elif args.play_copy:
            play_copy(entries[DISK])
    except (ValueError, OSError, zipfile.BadZipFile) as exc:
        sys.exit(str(exc))
