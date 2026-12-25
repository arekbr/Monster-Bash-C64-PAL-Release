# Building Monster Bash

## Use the supplied disk

From the top of the checkout, run any of the following with GNU Make and Python 3.10 or later. These targets work without the compiler or game resources.

| Command | Result |
| --- | --- |
| `make verify` | Checks the size and SHA-256 of [monster-bash.d64](../release/monster-bash.d64) |
| `make package` | Writes `build/monster-bash.zip` and reads all five files back |
| `make play-release` | Starts VICE with a copy in `build/play/monster-bash.d64` |

The play copy keeps your records between sessions. To start with an empty table, move that copy to a safe place before running `make play-release` again. The launcher uses the GTK3 version of `x64sc`, a separate [keyboard profile](../vice/keyboard.vicerc), PAL timing, sound and a 1541 on drive 8. The arrow keys and Space act as a joystick in port 2.

```sh
make play-release VICE=/path/to/x64sc
```

You can also mount a copy by hand. See the [player guide](../release/PLAY.txt).

## Build from source

Use [Oscar64 at 4a19987](https://github.com/drmortalwombat/oscar64/tree/4a19987a3cf788f2b5ce98464396f944e795867e) with the matching include directory and [SparkleCPP v3.3](https://github.com/spartaomg/SparkleCPP/releases/tag/v3.3) (3.3.260215). Several Oscar64 revisions report version 1.32.273. Check the commit when comparing builds.

The [resource manifest](../resources.json) lists 100 files with their sizes and SHA-256 digests. The graphics, sound tables and other extracted data come in a separate archive. Neither that archive nor the arcade ROMs are included here. The playable D64 and screenshots are already in the checkout.

```sh
python3 tools/resources.py /path/to/Monster-Bash-C64-resources.zip
make
make check
```

The importer checks the whole archive before writing anything. It refuses to replace a file with different contents. Run `make resources` to check an existing import.

Set tool paths through the environment or on the command line if the executables are outside your path.

```sh
make OSCAR64=/path/to/oscar64 SPARKLE=/path/to/sparkle
```

1. `tools/houses.py` converts the imported data into the three house files and the tables shared by the game. It writes them under `build/houses`.
2. Oscar64 compiles `src/main_title.c` and `src/main.c` as separate C64 programs. The title handles the records. The game stays in memory while the loader replaces one house at a time.
3. `tools/pack_sparkle.py` checks the memory ranges and feeds the programs and house data to Sparkle with [monster-bash.sls](../tools/monster-bash.sls). The result is `build/release/monster-bash.d64`.
4. `make check` repacks the local programs, compares every byte of the resulting disk and checks the resources. Saving a score changes the disk. Use a copy for play.

The [release checksum](../release/SHA256SUMS) covers the disk built on Apple silicon under macOS. With the same Oscar64 revision on x86-64 Linux, the generated `maze_actor` routine was three bytes shorter. The title and all three house files matched. To compare a local build with the supplied disk, run `cmp release/monster-bash.d64 build/release/monster-bash.d64`.

`make clean` removes the selected build and generated house data. It preserves the imported files, play copy and release disk.

## Other builds

- `make play` runs the local build in VICE. It mounts the image in the build directory directly.
- `make MODE=invincible` disables harmful player contacts for stress tests. Start it with `make play MODE=invincible`.
- `make LOADER=kernal` uses Exomizer's C64 `sfx` command and VICE's `c1541` to create `build/release-kernal/monster-bash.d64`. This disk supports virtual device traps, restarts after GAME OVER and omits the disk records.
- `make play LOADER=kernal SCENE=2` starts the castle using the linked symbols and the VICE monitor. Use 1, 2 or 3 for a direct start.

## Tests

Use a C99 compiler for the host checks and VICE 3.10 `x64sc` with its binary monitor for the C64 tests. The timing test reads the emulated CPU clock from VICE snapshots. The headless build of `x64sc` works for the tests. With the GTK3 build, use a display or run under `xvfb-run -a`.

| Command | Coverage |
| --- | --- |
| `make test-logic` | Game rules, pixel overlap and the 6502 mask routine in Oscar64's emulator |
| `make test` | Host checks, title, credits, three PAL starts, SID cadence, sprites, sword, raster timing and a short NTSC roof check |
| `make test-walkthrough` | Three rounds using joystick input, castle roof, five candles, last life, initials and a new game |
| `make test-scores` | Initials, cursor, two score slots, power cycle, recovery, failed reads, write protection and restart |
| `make test-pal PAL_FLAGS=--extended` | 107,000 active frames with changing inputs, rapid fire, high difficulty and clock checks |
| `make MODE=invincible test-pal PAL_FLAGS=--extended` | The same inputs with uninterrupted enemy and projectile traffic |

The optional arcade comparison needs MAME and a local Sega G-80 `monsterb` set. It was tested with MAME 0.289.

```sh
make test-arcade ARCADE_ROMPATH=/path/to/mame/roms ARCADE_OUT=build/arcade-run
```

The [engine notes](engine.md) cover the PAL frame budget, disk transfers, test methods and differences from the arcade game.
