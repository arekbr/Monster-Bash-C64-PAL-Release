#!/usr/bin/env python3
"""Start a normal-speed PAL session with keyboard joystick controls."""

import argparse
import os
import platform
import re
import shutil
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent


def start_house(disk, house):
    """Debugger shortcut for developer builds. Leave both D64 and PRG intact."""
    directory = disk.parent
    symbols = directory / 'game.raw.lbl'
    if not symbols.is_file():
        raise ValueError(f'The direct start needs {symbols}')
    labels = {
        n: int(a, 16)
        for a, n in re.findall(r'^al ([0-9a-fA-F]+) \.(\S+)$', symbols.read_text(), re.M)
    }
    script = directory / f'start-house{house}.mon'
    script.write_text(f'delete 1\n> ${labels["session"] + 7:04x} ${house:02x}\n')
    return ['-initbreak', hex(labels['load_house']), '-moncommands', str(script)]


def command_for(vice, disk, entry, keyboard, loader='sparkle', *, monitor=False, house=0):
    mac = platform.system() == 'Darwin'
    if vice == 'x64sc' and mac:
        candidates = (shutil.which(vice), '/opt/homebrew/bin/x64sc', '/Applications/vice/bin/x64sc')
        vice = next((path for path in candidates if path and os.access(path, os.X_OK)), vice)
    help_text = subprocess.run(
        [vice, '-help'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=10
    ).stdout
    drive = next(
        (option for option in ('-trapdevice8', '-virtualdev8') if option in help_text), None
    )
    if drive is None:
        raise ValueError('x64sc does not report a supported virtual drive 8 option')
    if loader == 'sparkle' and house:
        raise ValueError('Direct house starts require the KERNAL build')
    if loader == 'sparkle':
        drive_options = [
            '-drive8type',
            '1541',
            '-drive8truedrive',
            '+' + drive[1:],
            '-drive9type',
            '0',
            '-drive10type',
            '0',
            '-drive11type',
            '0',
            '+autostart-handle-tde',
        ]
    else:
        drive_options = ['+drive8truedrive', drive, '+autostart-handle-tde']
    options = [
        vice,
        *(['-default'] if monitor else []),
        '-config',
        str(keyboard),
        '-pal',
        '+autostart-delay-random',
        '+autostart-warp',
    ]
    if '+saveres' in help_text:
        options.append('+saveres')
    if '-minimized' in help_text:
        options.append('-minimized' if monitor else '+minimized')
    if monitor:
        options.extend(
            [
                '-warp',
                '+sound',
                '-refreshonbreak',
                '-raminitrandomchance',
                '0',
                '-controlport2device',
                '37',
            ]
        )
    else:
        options.extend(['+warp', '-speed', '100', '-sound', '-keyset', '-joydev2', '3'])
        if mac and '-sounddev' in help_text:
            options.extend(['-sounddev', 'coreaudio'])
    if house > 1:
        options.extend(start_house(disk, house))
    return [*options, *drive_options, '-8', str(disk), '-autostart', f'{disk}:{entry}']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vice', default='x64sc')
    parser.add_argument('--loader', choices=('sparkle', 'kernal'), default='sparkle')
    bundled_disk = HERE / 'monster-bash.d64'
    parser.add_argument('--disk', type=Path)
    parser.add_argument('--scene', type=int, choices=(0, 1, 2, 3), default=0)
    args = parser.parse_args()
    if args.scene and args.loader == 'sparkle':
        parser.error(
            'Direct scene launch requires the KERNAL build. Use make play LOADER=kernal SCENE=N.'
        )
    build = 'release-kernal' if args.loader == 'kernal' else 'release'
    default_disk = (
        bundled_disk if bundled_disk.is_file() else ROOT / 'build' / build / 'monster-bash.d64'
    )
    disk = (args.disk or default_disk).resolve()
    if not disk.is_file():
        parser.error(f'Disk image not found: {disk}')
    keyboard = HERE / 'keyboard.vicerc'
    if not keyboard.is_file():
        keyboard = ROOT / 'vice/keyboard.vicerc'
    entry = 'game' if args.scene else 'monster-bash'
    try:
        command = command_for(args.vice, disk, entry, keyboard, args.loader, house=args.scene)
        os.execvp(command[0], command)
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
