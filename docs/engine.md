# Engine notes

## One game, three data sets

`src/main_title.c` builds the title, credits and score editor. `src/main.c` builds the
resident game. The two programs share the card, sound and loader interfaces.
The game starts a session once. Completing a house changes the house number
and loads data at `$6000`. Death resets the field in memory and keeps its
remaining bonus. Finishing the cemetery advances the round and shows a card.
The session retains its score, lives, extra-life flag, difficulty and random
state throughout. The byte round counter wraps independently of the bounds on
each lookup table.

| Source | Responsibility |
| --- | --- |
| `game.h`, `game.c` | Session, field, entry, death, award, exit and PAL dispatch |
| `player.c` | Port 2 directions, paths, falling, doors, score, candles, power and cloud |
| `combat.c`, `mask_rows.c` | Pickups, all projectile types, candidate selection and mask overlap |
| `monsters.c` | Shared population, respawn, contacts and movement scheduler, plus maze movement and tongue |
| `dracula.c`, `flight.c` | Dracula's route selection and bat flight |
| `frankenstein_motion.c`, `wolves.c`, `scene2_doors.c` | Castle jumps, wolf posts and paired doors |
| `video.c`, `hud.c`, `lighting.c` | Sprite projection and changed screen cells for all houses |
| `mux.c`, `raster.c` | Sprite admission, ordering, double buffering and VIC-II IRQs |
| `sound.c`, `sound_driver.c` | Command queue, SID sequencer and sound effects |
| `tools/houses.py`, `tools/cemetery.py` | Build-time conversion of the resource archive into common tables and local data |

The host tests include the same gameplay code as the C64. The host supplies
ordinary arrays for the fixed addresses and a reference pixel-mask test.
`tests/mask_rows.c` exercises the machine routine in the Oscar64 emulator.

## Title and controls

The title, instructions and credits rotate every 500 PAL frames. The high
scores stay on screen until the player leaves. Up or C holds the credits.
During initials entry, the joystick controls the editor alone.

The C key connects CIA1 pins PA2 and PB4. The title pulls only PA2 low,
samples PB4 and returns port A to input before reading joystick 2 again.
A low PB4 before the scan means the line is already in use.

The title font at `$6000` holds the logo and lightning in slots 64 to 210.
`title_font` adds the parentheses and slash used in the credits and the
cursor for entering initials. The game keeps a separate 64-character font
for its cards.

## Memory during play

| Range | Owner |
| --- | --- |
| `$0002..$0004` | Sparkle scratch, saved around indexed data loads |
| `$00F7..$00FE` | Eight foreground scratch bytes shared by the mask and sprite routines |
| `$0160..$03FF` | Sparkle loader and link table, including the saver entry |
| `$0400..$0405`, `$0450..$0456` | Title/game transfer stub and final score message |
| `$0700..$07FF` | Title high-score I/O page |
| `$0801..$36FF` | Startup, low code and constants |
| `$3700..$3E7F`, `$3E80..$3FFF` | Session and working state, then Oscar64 stack |
| `$4000..$41FF`, `$4200..$43FF` | Card font and optional KERNAL loader |
| `$4400..$47FF` | Shared screen, including eight sprite pointers at `$47F8` |
| `$4800..$53FF` | Player walk frames |
| `$5400..$563F` | Blank, clipped clouds, merged player and paired-shot buffers |
| `$5640..$5F7F` | Projectile, firing and death frames |
| `$5F80..$5FFF` | Two sprite buffers for aligned vertical shots |
| `$6000..$97FF` | Replaceable 14 KiB house window |
| `$9800..$CFFF` | Upper resident code and constants |
| `$D000..$DFFF` | I/O registers or SID code and data in underlying RAM |
| `$E000..$EFFF` | Shift tables generated once before the first house |
| `$F000..$FFEF` | High resident code and constants, below the vectors |

### House window

The first 2 KiB hold the writable character set. Sprite slots 160–215 occupy
`$6800..$75FF`. Screen cells start at `$7600`, packed colour pairs at `$7A00` and
the 32-column navigation grid at `$7C00`. The loader clears the first signature
byte before reading and checks `MBH` plus the house number at `$8000` afterwards.
Header offsets are relative to `$6000`. Variable data include routes, masks,
animations and small patches for lights and doors. No data set has an entry
point. The packers reject overlap with the resident program.

| House | Unpacked bytes | Notes |
| --- | ---: | --- |
| Dracula | 10,813 | Five lamps, flight and perch data |
| Castle | 14,122 | Jump nodes, doors, prone wolves and sorted post choices |
| Cemetery | 11,398 | Three maze layouts, a shared tile dictionary and three colour states |

The castle leaves 214 bytes in the window. The cemetery stores no file data
from `$8D00` upward. On entry, `expand_maze` expands the round's layout in place
and builds page-indexed lists for gates, walls and floor in that space.
A respawn uses the expanded buffers directly. The second and third layouts
reuse art from the first, including two decorative substitutes. Navigation and
visible gates are checked against the arcade grid independently of the artwork.
The arcade floors are much darker than C64 red and green. The floor glyph lights
one pixel in four over black, so the player's red hair stands out in all three
colour states. Closed gates use one ink on black in their own colour.
On a switch, the renderer updates interactive gates first and spends the
remaining raster time on walls and floor. In the castle, both door pairs can
interrupt an ongoing moon or candle repaint. The asset generator verifies that
their cell ranges are disjoint.

The 16 walking poses in the cemetery have even step sizes. For each pair
of poses, the generator finds the last even offset where the silhouettes
intersect on one row or column. It checks every smaller even offset and packs
the two limits in a byte. The index and table occupy unused sprite slots 201
and 204–207 in that house. Other offsets use the row masks. In both the castle
and the cemetery, active enemy poses within four pixels on both axes always
touch. In the castle the same guarantee holds up to nine pixels horizontally.
The host test rebuilds wide rows independently and checks all 961,732 pose
pairs and relative positions, including odd offsets.

Regular shots use only a 6×2 or 2×6 area of the 8×8 source cell. The contact
test excludes the empty margins before shifting a mask. A separate reference
checks all four projectile shapes against 62 target poses in 377,208 relative
positions. The foreground scans the boss and first six slots in every house,
then checks the higher slots present in that house.

## Frame schedule

The raster IRQ exchanges the completed sprite list at line 0. The main loop
samples the joystick, calls `play_frame` once and publishes the next list. Walking
advances one pixel in four out of five PAL frames, about 40 pixels per second.
Each shot needs a fresh fire edge. As at `$0C55..$0C85`, a direction change
is required only when firing from the third slot. A released earlier slot can
be used immediately. House timers for candle burn, doors and cloud motion
still run twice per five frames. Enemies have individual countdowns.
At most two spiders make a path decision and move per frame. Further visits
stay due. The cemetery still allows eight spiders.

The IRQ acknowledges each raster event at entry. It sets the sky at the top,
returns the background to black at line 51 and changes reused roof pointers
at line 56 after the last visible roof rows. The next compare is checked again
after programming `$D012` in case a VIC bad line delayed the write. The lower
border IRQ runs the sound service. IRQ code saves A, X, Y and `$01` and leaves
the compiler's zero page and software stack alone.

The sword occupies four writable glyphs. Once the sprite list is published,
the foreground waits for the VIC to finish both character rows before updating
the sword in place. A late frame leaves the request pending. The smoke test
checks the raster line of each update against the actual cell position.

Sprites are sorted by Y, preserving the previous order for ties. A channel can
be reused after 25 lines. There are seven permanent roof channels in the first
house and four in the other two. A vacant upper bat perch can show a second
vertical shot. Pointers 182–195 in Dracula's house hold the 14 offsets that
fit below the original Y position without changing the last roof DMA line.
Three lower perches and stationary candles use characters. The tongue overlays
up to six cells and restores the current tiles and colours as it retracts.

When nine sprites would share a band, the renderer can share exact bat images,
merge player colour planes or draw two regular shots in one sprite. For aligned
pairs the generator supplies two horizontal rows or one vertical column for each
spacing. Contacts, flight paths and hit masks remain separate. If the band is
still full, the renderer ends a regular shot or delays a minor enemy and removes
its contacts. A charged shot, the player and the boss keep their slots. Timing
reports count each compromise separately. A dropped sprite after admission is a
test failure.

The SID command ring contains 16 entries. Each border IRQ takes at most four
commands and advances the sequencer by six arcade ticks per five PAL frames.
The core selects RAM with `$01 = $34`, then restores `$35` for SID writes.
Effects use the third voice according to priority, then resume the current
music. A separate card IRQ maintains sound while the sprite IRQ is inactive.

## Disk and records

Sparkle index 0 is the title, 1 the game and 2–4 the house data. The six-byte
transfer at `$0400` loads a program and jumps to `$080D`. A house load calls
`$019C` and returns to the same program with interrupts disabled. The game
keeps Sparkle's IEC latch intact and selects the VIC bank through CIA2's data
direction register.

After GAME OVER, the game passes `MBHS` and three packed BCD bytes in units of
100 points to the title. Bundles `$10/$11` and `$12/$13` provide alternating
savers and records. The title validates the CRC, serial, BCD values, ordering
and initials. Before saving, the title uses Sparkle's custom plugin at `$14`
to sample the 1541 write-protect switch. The title holds a 33-byte routine at
`$4000`, which the plugin runs at `$0200` in the drive. The C64 and drive
exchange one bit on the serial bus while the title IRQ is paused. For a
protected disk the title skips the saver and displays `DISK IS READ ONLY`.
After writing the older slot it invalidates the read buffer and requires a
fresh read before accepting the save. Edits change only the selected row and
cursor. After a save the title also updates the instructions so it can sample
FIRE again without clearing and redrawing the entire table.

With a 1541 in cycle-exact VICE, the measured data reads were 1.47 s for the
castle, 1.15 s for the cemetery and 1.14 s for Dracula's house on the next
round. Timings cover the indexed reads only. The first FIRE loads the game,
the initial house and a short player card in about 8.2 seconds. Release and
press FIRE again to skip a card.

The KERNAL build uses the same game and data. Its title loads the compressed
`GAME` program. The game saves zero page across each standard LOAD of
`HOUSE1`, `HOUSE2` or `HOUSE3` and checks the same header.

## Arcade reference and verification

The aim is the arcade rules at PAL speed. The hardware schedulers, sprite
limits and sound chips differ. These cases deliberately depart from the Z80
code where the original operation loses state or reaches the wrong object.

| Z80 site | Port behaviour |
| --- | --- |
| `$1F31`, `$E396` | Drawing a grave at the right edge cannot write the difficulty byte. |
| `$1E43`, `$2BD8` | Check the full BCD score for the one-time extra life. Commit a depleted candle bonus as zero. |
| `$27A1`, `$286B` | Keep a bat moving when it chooses a vertical route. |
| `$3862`, `$3889` | Count time independently of registers changed by handlers. |
| `$39BA..$39C8` | Test the leading edge of a charged shot both to the right and down. Preserve the charge if it has no room to move. |
| `$3EC8`, `$3ED0` | Use the projectile's type before releasing it when testing a boss hit. |
| `$43F0` | Include both of the last two spider identifiers in contacts. |
| `$5185`, `$545B` | Release the correct wolf post and share the displayed pose with its collision mask. |
| `$6764`, `$0EFD` | Count actors once, exclude doors from the population and avoid unsigned underflow. |

The PAL budget is 312 lines × 63 cycles = 19,656 cycles including IRQs and VIC
stalls. `tests/timing.py` samples the return from `video_frame`, compares the
emulated CPU clock across uninterrupted spans and checks the IRQ, logic, list
and audio counters. The last active frame reaches the border IRQ before
a respawn or disk load. Resetting the sound driver preserves its diagnostic
counters. The timing test selects a house and round and replenishes lives on long
runs. Disk loads, setup and cards are outside those spans.

`tests/walkthrough.py` uses only joystick input. It checks all nine house exits,
the fourth-round card, a new life sequence, initials and a clean restart. Its
two shorter routes verify the roof reuse deadline and the ten palette changes
of the five-candle award. `tests/arcade.py` uses separate fixtures to compare
MAME and VICE, including 700 cells per cemetery layout. The transition test
also compares 40,240 bytes of resident code, tables, card font and sprites
before and after each forced house change. A PAL C64 with a real
1541 remains the final check for drive compatibility, display and sound.
