"""Common validation for both loaders. Only the title and game contain code."""

from pathlib import Path


def check_game(directory):
    image = (directory / 'game.raw.prg').read_bytes()
    if image[:2] != b'\x01\x08' or not 0x9800 < 0x07FF + len(image) <= 0xFFF0:
        raise ValueError('The resident game must load at $0801 and preserve the vectors')
    if any(image[0x6000 - 0x07FF : 0x9800 - 0x07FF]):
        raise ValueError('The linked game overlaps the house window')


def houses(directory, work):
    check_game(directory)
    for i in range(1, 4):
        name = f'house{i}'
        path = directory.parent / 'houses' / f'{name}.bin'
        data = path.read_bytes()
        # The last part of the cemetery window holds runtime palette tables.
        limit = 0x2D00 if i == 3 else 0x3800
        if not 0x2110 <= len(data) <= limit or data[0x2000:0x2004] != b'MBH' + bytes([i]):
            raise ValueError(f'Invalid house data in {path}')
        payload = Path(work) / f'{name}.prg'
        payload.write_bytes(b'\x00\x60' + data)
        yield name, payload
