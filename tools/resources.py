#!/usr/bin/env python3
"""Import or verify the local resource files required by the game."""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def required_files():
    manifest = json.loads((ROOT / 'resources.json').read_text())
    if manifest['format'] != 1:
        raise ValueError('Unsupported resource manifest')
    return manifest['files']


def verify(data, name, expected):
    if len(data) != expected['bytes']:
        raise ValueError('Incorrect resource size: ' + name)
    if hashlib.sha256(data).hexdigest() != expected['sha256']:
        raise ValueError('Incorrect resource checksum: ' + name)


def import_files(archive, files):
    with zipfile.ZipFile(archive) as source:
        if len(source.namelist()) != len(files) or set(source.namelist()) != set(files):
            raise ValueError('The archive does not match resources.json')
        contents = {}
        for name, expected in files.items():
            path = Path(name)
            if path.is_absolute() or '..' in path.parts:
                raise ValueError('Invalid resource path: ' + name)
            target = ROOT / path
            if not target.resolve().is_relative_to(ROOT):
                raise ValueError('Resource path leaves the project: ' + name)
            data = source.read(name)
            verify(data, name, expected)
            if target.exists() and target.read_bytes() != data:
                raise ValueError('Refusing to replace a modified resource: ' + name)
            contents[name] = data
    # Validate the complete archive before creating any files.
    for name, data in contents.items():
        target = ROOT / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)


def check_files(files):
    for name, expected in files.items():
        path = ROOT / name
        if not path.is_file():
            raise ValueError('Missing resource: ' + name + '; import the resource archive first')
        verify(path.read_bytes(), name, expected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', nargs='?', type=Path)
    args = parser.parse_args()
    files = required_files()
    if args.archive:
        import_files(args.archive, files)
    check_files(files)
    print(f'{len(files)} resource files verified')


if __name__ == '__main__':
    main()
