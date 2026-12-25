#!/usr/bin/env python3
"""Binary monitor helpers shared by the D64 tests."""

import json
import os
import re
import signal
import socket
import struct
import subprocess
import sys
import time
from contextlib import contextmanager
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from play import command_for


class Monitor:
    def __init__(self, port):
        self.sock = socket.create_connection(('127.0.0.1', port), timeout=2)
        self.sock.settimeout(30)
        self.request = 0
        self.stopped = None

    def exact(self, count):
        result = bytearray()
        while len(result) < count:
            part = self.sock.recv(count - len(result))
            if not part:
                raise ConnectionError('VICE closed its monitor')
            result.extend(part)
        return result

    def packet(self):
        header = self.exact(12)
        if header[0] != 2:
            raise ValueError('Invalid monitor packet')
        size, kind, error, request = struct.unpack('<IBBI', header[2:])
        body = self.exact(size)
        if kind == 0x62:
            self.stopped = struct.unpack_from('<H', body)[0]
        elif kind == 0x63:
            self.stopped = None
        return kind, error, request, body

    def command(self, kind, body=b''):
        self.request += 1
        self.sock.sendall(struct.pack('<BBIIB', 2, 2, len(body), self.request, kind) + body)
        while True:
            response, error, request, result = self.packet()
            if request == self.request:
                if error:
                    raise RuntimeError(f'Monitor command {kind:02x}: error {error:02x}')
                return result

    def memory(self, address, count):
        result = self.command(1, struct.pack('<BHHBH', 0, address, address + count - 1, 0, 0))
        if len(result) != count + 2 or int.from_bytes(result[:2], 'little') != count:
            raise ValueError('Short monitor memory read')
        return result[2:]

    def write_byte(self, address, value):
        self.command(2, struct.pack('<BHHBHB', 0, address, address, 0, 0, value))

    def registers(self):
        names = self.command(0x83, b'\0')
        registers = self.command(0x31, b'\0')

        def items(data):
            cursor = 2
            while cursor < len(data):
                size = data[cursor]
                yield data[cursor + 1 : cursor + 1 + size]
                cursor += 1 + size

        values = {item[0]: int.from_bytes(item[1:3], 'little') for item in items(registers)}
        return {
            item[3 : 3 + item[2]].decode('ascii'): values[item[0]]
            for item in items(names)
            if item[0] in values
        }

    def raster_position(self):
        position = self.registers()
        return position['LIN'], position['CYC']

    def joystick(self, pressed):
        self.command(0xA2, struct.pack('<HH', 1, 255 & ~pressed))

    def checkpoint(self, address):
        result = self.command(0x12, struct.pack('<HHBBBBB', address, address, 1, 1, 4, 0, 0))
        return int.from_bytes(result[:4], 'little')

    def advance(self, address=None):
        self.command(0xAA)
        self.stopped = None
        while self.stopped is None:
            self.packet()
        if address is not None and self.stopped != address:
            raise AssertionError(f'Unexpected stop at {self.stopped:04x}')
        return self.stopped


class Symbols:
    def __init__(self, directory, name):
        self.labels = {
            n.lstrip('.'): int(a, 16)
            for a, n in re.findall(
                r'^al ([0-9a-fA-F]+) (\S+)$', (directory / (name + '.raw.lbl')).read_text(), re.M
            )
        }
        data = json.loads((directory / (name + '.raw.dbj')).read_text())
        self.variables = {v['name']: v for v in data['variables']}
        self.types = {t['typeid']: t for t in data['types']}
        self.assembly = (directory / (name + '.raw.asm')).read_text()

    def read(self, monitor, name):
        variable = self.variables[name]
        size = self.types[variable['typeid']]['size']
        return int.from_bytes(monitor.memory(variable['start'], size), 'little')

    def address(self, name, field=None):
        value = self.variables[name]
        if field is None:
            return value['start']
        members = self.types[value['typeid']]['members']
        return value['start'] + next(m['offset'] for m in members if m['name'] == field)

    def state(self, monitor, name, field=None, count=1):
        return monitor.memory(self.address(name, field), count)

    def value(self, monitor, name, field, count=1):
        return int.from_bytes(self.state(monitor, name, field, count), 'little')

    def check_clock(self, monitor, pending=1):
        for name in (
            'missed_frames',
            'late_frames',
            'repeated_frames',
            'char_stage_overflows',
            'sound_overflows',
            'load_error',
        ):
            value = self.read(monitor, name)
            assert not value, (name, value)
        frames = self.read(monitor, 'frame_count')
        logic = self.read(monitor, 'logic_frames')
        assert frames == ((logic + pending) & 65535), (frames, logic)
        return frames


@contextmanager
def vice_session(
    args, output, entry='monster-bash', disk=None, *, ntsc=False, read_only=False, drive_rpm=None
):
    output = output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    keyboard = output / 'vice.ini'
    keyboard.write_text('[Version]\nConfigVersion=3.10\n\n[C64SC]\nSaveResourcesOnExit=0\n')
    disk = disk or args.build / 'monster-bash.d64'
    disk = disk.resolve()
    with socket.socket() as reservation:
        reservation.bind(('127.0.0.1', 0))
        port = reservation.getsockname()[1]
    boot = 'monster-bash' if args.loader == 'sparkle' else entry
    command = command_for(args.vice, disk, boot, keyboard, args.loader, monitor=True)
    if read_only:
        command.insert(command.index('-8'), '-attach8ro')
    if drive_rpm is not None:
        command += ['-drive8rpm', str(drive_rpm * 100)]
    if ntsc:
        command += ['-ntsc', '-VICIImodel', '6567']
    command += [
        '-logfile',
        str(output / 'vice-state.log'),
        '-binarymonitor',
        '-binarymonitoraddress',
        f'127.0.0.1:{port}',
    ]
    points = []
    monitor = None
    with (output / 'vice.log').open('wb') as log:
        process = subprocess.Popen(
            command,
            cwd=output,
            stdin=subprocess.DEVNULL,
            stdout=log,
            stderr=subprocess.STDOUT,
            start_new_session=True,
        )

    def stop(address, frames=1):
        for point in points:
            monitor.command(0x13, point.to_bytes(4, 'little'))
        points[:] = [monitor.checkpoint(address)]
        for _ in range(frames):
            monitor.advance(address)

    try:
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            try:
                monitor = Monitor(port)
                break
            except OSError:
                if process.poll() is not None:
                    raise RuntimeError('VICE stopped during startup')
                time.sleep(0.03)
        if monitor is None:
            raise TimeoutError('VICE monitor did not open')
        monitor.sock.settimeout(45)
        monitor.joystick(0)
        yield monitor, stop
    finally:
        if monitor:
            try:
                monitor.sock.settimeout(2)
                monitor.command(0xBB)
            except (OSError, ConnectionError):
                pass
            monitor.sock.close()
        try:
            process.wait(timeout=3)
        except subprocess.TimeoutExpired:
            os.killpg(process.pid, signal.SIGTERM)
            process.wait(timeout=3)


def await_ready(monitor, stop, symbols, breakpoint, variable='char_game_ready'):
    stop(breakpoint)
    for _ in range(350):
        if symbols.read(monitor, variable) == 165:
            return
        monitor.advance(breakpoint)
    raise AssertionError(f'{variable} never became ready')


def load_from_title(monitor, stop, title, game, house=1):
    monitor.joystick(16)
    stop(title.labels['title_load'])
    monitor.joystick(0)
    stop(0x080D)
    if house != 1:
        # Only cold fixtures choose a later house. A walkthrough never
        # writes machine state or changes the index passed to the loader.
        stop(game.labels['load_house'])
        monitor.write_byte(game.address('session', 'house'), house)


def start_game(monitor, stop, game, title=None, house=1):
    if title is not None:
        await_ready(monitor, stop, title, title.labels['screen_irq'], 'title_ready')
        load_from_title(monitor, stop, title, game, house)
    elif house != 1:
        # Opening the binary monitor would consume a -moncommands script
        # before autostart. Set the same breakpoint via this connection.
        stop(game.labels['load_house'])
        monitor.write_byte(game.address('session', 'house'), house)
    at = game.labels['play_frame']
    await_ready(monitor, stop, game, at)
    assert game.value(monitor, 'session', 'house') == house
    assert monitor.memory(0x8000, 4) == b'MBH' + bytes([house])
    return at
