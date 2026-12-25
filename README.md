# Monster Bash

A one-player game for the **PAL Commodore 64**, based on Sega's 1982 arcade game. Climb past the bats in Dracula's house, slip through the doors of Frankenstein's castle and catch Chameleon Man in the graveyard. You get one Superzap each time you take the sword. Make it count.

[**Download the D64**](release/monster-bash.d64?raw=1) · [Player guide](release/PLAY.txt) · [SHA-256](release/SHA256SUMS) · [Build guide](docs/build.md)

<p>
  <img src="docs/title.png" width="49%" alt="Lightning strikes behind the Monster Bash title">
  <img src="docs/game.png" width="49%" alt="A Superzap heads for Dracula at the top of the house">
</p>

## Play

Mount a writable copy of the disk in **drive 8**. Use a single 1541 and leave the disk in the drive. In VICE, choose a PAL C64, enable true drive emulation and turn off virtual device traps for drive 8.

```basic
LOAD"MONSTER-BASH",8,1
RUN
```

Connect a joystick to **port 2**. Press **Fire** to start. Allow about eight seconds for the first house to load. Release Fire and press it again to skip the player or round card.

| Action | Control |
| --- | --- |
| Show high scores from the title | Left |
| Show instructions | Right |
| Show credits | Up or the C64 key `C` |
| Walk, climb and aim | Move the joystick |
| Go through a door | Up |
| Shoot | Tap Fire once per shot |

With VICE installed, `make play-release` runs the supplied disk with the arrow keys and Space. It keeps a separate copy for your scores.

## The three houses

**Dracula's house.** Head for the flashing sword in the middle of the house. If it's dark, walk past a candle to light it. One candle is enough. Each is worth 100 points. Get all five burning at once for an extra 1,000.

**Frankenstein's castle.** Watch the doors. When a pair lights up, push up at one door to come out of the other. The pair closes behind you. Leave yourself a way past the wolves.

**Chameleon Man's graveyard.** Step on the coloured switches to change which gates are open. Keep clear of the long tongue. Beat Chameleon Man to start the next round back at Dracula's house.

<p>
  <img src="docs/castle.png" width="49%" alt="A pair of doors lights up as wolves patrol Frankenstein's castle">
  <img src="docs/graveyard.png" width="49%" alt="Chameleon Man gives chase through the red graveyard maze">
</p>

Ordinary shots deal with the smaller creatures and slow down Dracula and Frankenstein. Walk through the flashing sword to charge one **Superzap**. Let your earlier shots clear, face the master of the house and tap Fire. If you miss, go back for the sword.

Each master is worth **1,000 points** plus the bonus still on the clock. You start with three lives and earn one extra life at **10,000 points**.

## High scores

After GAME OVER, release Fire and press it again. If you made the top five, use up and down to change a letter and left and right to move the cursor. Press Fire to save all three initials. Press again to play.

The records stay on the game disk. If you see `DISK IS READ ONLY` or `DISK WRITE FAILED`, you can still play another game. See the [player guide](release/PLAY.txt) for details.

## Build and test

`make verify` checks the supplied D64. `make package` puts the disk, guide, checksum and license files in `build/monster-bash.zip`. Neither command needs the arcade data.

To rebuild the game, you need the separate set of 100 files listed in [resources.json](resources.json). The [build guide](docs/build.md) covers the tools, import and tests. The [engine notes](docs/engine.md) describe the sprite routines, SID player, disk layout and differences from the arcade game.

## Credits

Original [Monster Bash](https://www.sega.jp/history/arcade/product/8394/) arcade game designed and programmed by **[Steve Hanawa](https://www.arcade-history.com/game/1661/monster-bash)**. Original game (C) SEGA 1982.

**Sparkle loader by Sparta/OMG**. [SparkleCPP](https://github.com/spartaomg/SparkleCPP/releases/tag/v3.3) packs the disk and saves the high scores. The [loader license](LICENSE-Sparkle.txt) is included in the player ZIP.

[Oscar64](https://github.com/drmortalwombat/oscar64) by **drmortalwombat and contributors** compiles the game. The [license supplied with Oscar64](licenses/GPL-3.0.txt) is included in the player ZIP.

**VICE** provides `x64sc` for testing. The optional KERNAL disk uses **Exomizer** by **Magnus Lind** and `c1541` from VICE. **MAME** runs the arcade game for comparison.

The [in-game credits](docs/credits.png) follow the instructions. Hold **C** or push up on the title screen to keep them in view.

## License

Our own code in this repository is available under the [MIT License](LICENSE). That covers the source, tools, tests and build files.

The license does not cover the Monster Bash name, characters, graphics, sound or level data, including the copies on the D64 and in the screenshots. Those belong to their owners. Original game (C) SEGA 1982. This is a free fan-made port, not affiliated with or endorsed by SEGA.

Sparkle and Oscar64 keep their own licenses: [LICENSE-Sparkle.txt](LICENSE-Sparkle.txt) and [licenses/GPL-3.0.txt](licenses/GPL-3.0.txt).
