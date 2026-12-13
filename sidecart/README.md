# Duke3D Accelerator

Microfirmware for the [SidecarTridge Multi-device](https://sidecartridge.com)
that draws Duke Nukem 3D's 3D view for the Atari port (`DUKE3D.TOS`). In
the source it goes by MD/Duke for short.

The Atari keeps running the game: the actors and the CON scripts, the
player, the status bar, the weapon, menus and messages, and the keyboard
and joystick. Each frame it sends the Multi-device the view, the sectors
and walls that changed since it last sent them, and the sprites, as
`animatesprites` leaves them, in and beside the sectors drawn last frame.
The Multi-device's RP2040, at 400 MHz, draws the view with the game's own
Build engine, ported to it, into the cartridge window, while the Atari
runs the next frame's game.

On a TT's or a Falcon's 256 colours, the RP2040 draws the view at half the
screen's size each way (160 x 100 for the full view), draws the weapon and
the other large pictures over it, and turns it into the screen's own 8
bit-planes, each of its pixels 2 x 2 of the screen's. The Atari copies
those to the screen as they are: it doesn't convert the view. It draws
the small pictures over the view itself, at the screen's full size, so
the text stays sharp, and converts only the 16-pixel groups under them.
It draws the status bar as usual.

On an ST's 16 colours it does the same in an ST's 4 planes: the Atari
chooses the 16 colours and sends each of the palette's 256 as a dither
of two of them, and the RP2040 dithers its view into planes through
that, as atarist-rott's accelerator does. The Atari copies them to the
screen as they are, each row to two lines.

`+scchunky` has the RP2040 send the view as pixels instead, at half the
width (up to 160 x 200, in low detail), for the Atari to convert to the
screen, each pixel twice across, with the weapon and the status bar
drawn over it, as an ST did before.

Without the Multi-device, or if it stops answering, `DUKE3D.TOS` draws
the view itself, so one program serves both.

## Installation

You need a SidecarTridge Multi-device with about 15 MB free on its
microSD card: 11 MB for a copy of the shareware `DUKE3D.GRP` (26 MB for
the full game's), and about 1 MB for each level it has made. You put
only the firmware there yourself: the game copies its GRP the first time.

1. Build the firmware (`make build` here, below) and copy
   `dist/<uuid>.uf2` and `dist/<uuid>.json` into `/apps` on the microSD
   card.
2. On the Booster screen, press Esc for the app list and select the
   Duke3D Accelerator. The Atari restarts, and the cartridge says it is
   ready as it boots.
3. Run `DUKE3D.TOS` as usual. The first time, it copies `DUKE3D.GRP` to
   `/duke3d` on the card before the game starts (Esc cancels it, and the
   Atari then draws the view itself):

   ```
   Duke3D Accelerator <version>: DUKE3D.GRP not on SD card
   Copying DUKE3D.GRP to your SD card (Esc to cancel): 42%
   SidecarT: Duke3D Accelerator <version> draws the view
   ```

`+nosidecart` on the command line (or in `DUKEARGS.TXT`) leaves the
cartridge alone; `+scsync` waits for each frame rather than drawing it
while the Atari runs the next. `+scchunky` sends the view as pixels
(above), and `+scsmall=N` sets the largest picture (in pixels) the Atari
draws over the view itself, 2,400 by default, 0 for none.

## Each level

Once a level is loaded, the Atari sends its sectors and walls (MAP, a
part at a time, each written to the card before the next) and the tiles
it can show (LEVEL): those of its walls, floors, ceilings and sky first,
then every frame its sprites can take, as `cacheit` marks them, and the
scraps things break into. With 8 planes, the pictures drawn over the
view go too: the weapons, the HUD of the larger screen sizes and the
fonts, though not the status bar. The
RP2040 reads those tiles from its copy of the GRP and makes the level's
pack in its flash: the map, the tiles, the palette's shades and
remaps, the translucency table. A pack made before is taken from the
card instead.

The pack has 992 KB of flash, and about 200 KB of it is the map and the
tables, which leaves about 790 KB for the art. A shareware level wants
about 2 MB of it, so most tiles go in at half size, the sprites' first,
then the largest. E1L1: 635 tiles, 444 of them at half size. The views
show it as softer textures and sprites.

## Each frame

With planes, 8 on a TT or a Falcon and 4 on an ST (`sc_planes_frame`,
`Game/src/sc_duke.c`):

1. The Atari runs the game for frame N. In `displayrooms`, in place of
   `drawrooms`, `animatesprites` and `drawmasks` (`sc_frame`), it makes
   frame N's records: the view, the changed sectors and walls, and the
   sprites.
2. The weapon, the HUD and the text go through `rotatesprite` as usual,
   and `sc_rotate` takes each one that falls over the view. A large or
   translucent picture, or a turned or scaled one, goes into the frame as
   a ROTATE record, for the RP2040 to draw over its view. A small solid
   one (2,400 pixels at most, `+scsmall=N`) the Atari draws itself, into
   its own frame buffer, after filling its 16-pixel groups with colour
   255 to mark them.
3. At present (`sc_present_planes`), the Atari copies frame N-1's planes
   from the cartridge window to the screen (`sc_copy_planes`,
   `sc_cart.S`), each row to two lines (four on a TT, which shows each
   of the 240 lines twice), and sends frame N. The groups it marked it converts
   with STDL's c2p and lays over the planes where they aren't 255. STDL
   then converts the screen's border and status bar, if they changed,
   and shows the screen.
4. The RP2040 draws frame N's view at 160 x 100, then the ROTATE records
   over it, and converts it to planes in place, while the Atari runs the
   next frame's game.

On an ST (`sc_copy_planes4`, `sc_merge4`):
- The view's box is the Atari's own on every page of STDL's
  (`STDL_SDL2_SetOwnBox`): STDL converts, clears and catches up nothing
  there, so the planes go onto the page about to be shown alone.
- The 16 colours are the Atari's, made from those on the screen (the
  frames' come back in the status words, `MD_ST_COLOURS`), and given to
  STDL for the rest of the screen. Each of the palette's 256 goes to the
  RP2040 as two of the 16 and how much of each (PALETTE), and `r_planes4`
  dithers the view through that, with a 4 x 4 Bayer cell.
- A palette change (a flash, a fade) moves the 16 colours and keeps the
  map, so neither side converts again; a new map is made only when the
  colours on the screen no longer fit.
- The small pictures the Atari draws that are the same as the last
  frame's (the text, mostly) it lays over the planes again from the
  last frame's merge, without drawing them.
- When nothing outside the view was drawn on, it copies none of the
  rest of the screen to STDL.

A tilted view (when the player is dead, hit or looking aside) is a ROTATE
record too: the game draws its view into a tile and turns that onto the
screen, so the RP2040 draws the view into a square of its RAM and turns
it onto its 160 x 100.

Without planes, `sc_frame` waits for frame N-1, copies it as pixels
for STDL to convert with the rest of the screen, and sends frame N. The
weapon and the status bar the Atari draws as usual. A tilted view is
drawn at 160 by 160, as the game's own low detail draws it, and the
Atari turns it onto the screen.

Either way, the view is a frame behind the game. The sectors the RP2040
drew come back with the view, for the next frame's sprites and the
automap, and so do the tiles it used, for the game's `gotpic`.

The Atari draws the view itself for mirrors and SE40's rooms over rooms,
and with planes it falls back to the pixels for the menus, the help
and the console, the automap, a camera's view, and a view taller than
200 rows.

## Speed

In Hatari, the shareware `DEMO3.DMO`'s first 120 frames in low detail (one
tic a frame, `+bench=1`; an ST drawing them itself, the first 30), ms a
frame and frames a second:

| | the Atari draws | the Duke3D Accelerator draws, as pixels | as planes |
| --- | --- | --- | --- |
| TT, 32 MHz, TT-RAM | 167.6 (6.0) | 78.3 (12.8) | 51.2 (19.5) |
| Falcon, 16 MHz, no fast RAM | 424.3 (2.4) | 190.2 (5.3) | 121.5 (8.2) |
| STE, 8 MHz | 4,007 (0.25) | 2,369 (0.42) | 267.2 (3.7) |
| Mega STE, 16 MHz with its cache | 2,197 (0.46) | 1,287 (0.78) | 160.1 (6.2) |

As planes, the TT no longer converts the view: STDL's conversion of the
screen goes from 22 ms a frame to 1.4, and the view's copy is 8.9 ms.
The whole of `DEMO1.DMO` goes from 116.5 ms a frame to 45.6, and of
`DEMO2.DMO` from 85.7 to 48.9. What is left is mostly the game's logic.
With its idle work skipped since, and the work around the view cut
down, as planes the TT's 120 frames take 38.4 ms (38.1 with
`DUKE3DP.TOS`, the build from gcc 13, LTO and PGO), the Falcon's 92.0,
and the whole of `DEMO1.DMO` and `DEMO2.DMO` 39.5 and 42.3 (38.8 and
40.8); the logic is 10.7 to 15.5 ms a tic in `DUKE3DP.TOS`. The
Atari's engine then hardly calls `faketimerhandler`, which takes in the
tics the game owes, so in play the game takes them in itself before the
logic, up to two a frame (`+catchup=N`): it keeps time on Hatari's TT,
and a real TT trades some frames for most of the speed
([doc/ATARI.md](../doc/ATARI.md), "In play").

As planes, an ST converts nothing of the view either: its frame is the
copy of the planes (12.1 ms on a Mega STE, 17.0 on an STE), the game's
logic (76.0 and 128.1 ms a tic), the frame's records and
`animatesprites`, and the status bar. In play it runs one tic a frame,
its logic alone being longer than 1/30 s: standing in E1L1, an STE
draws 5.7 frames a second and a Mega STE 9.2, the game at 19% and at
31% of its speed. With the accelerator
an ST reads few tiles of its own, and a 4 MB ST's art cache is 384 KB
([doc/ATARI.md](../doc/ATARI.md), "An ST's RAM"). Its logic is the
limit. [doc/ATARI.md](../doc/ATARI.md) has the rest, and
what that means on a real TT.

## Building

The firmware needs the Arm GNU toolchain and the submodules
(`git submodule update --init --recursive` in the repository root). The
cartridge stub is built with `stcmd`, as the game is.

```sh
export PICO_TOOLCHAIN_PATH=/path/to/arm-none-eabi/bin
make build     # release firmware: dist/<uuid>.uf2 and .json
make debug     # debug firmware, with a serial console
```

`version.txt` holds the version. `MD_PROTOCOL_VERSION`
(`include/duke_md_protocol.h`) must be the same in `DUKE3D.TOS` and the
firmware: with a mismatch the Atari says so and draws the view itself.

## How it works

| Where | What |
| --- | --- |
| `include/duke_md_protocol.h` | The protocol, shared by both sides: the window's layout, the status words, the commands, a frame's records and the pack's format |
| `../Game/src/sc_duke.c`, `sc_cart.S` | The Atari's side: HELLO and the copy of the GRP, the level, the frame's records, the copy of the view |
| `rp/src/md_proto.c` | Decodes the commands, read through ROM3, in an interrupt into a queue |
| `rp/src/md_main.c` | The commands: HELLO, the GRP's copy, MAP, LEVEL, frames |
| `rp/src/md_sd.c` | The SD card: the GRP, the map, and the packs made before |
| `rp/src/md_build.c` | Makes a level's pack from the GRP |
| `rp/src/md_pack.c` | The pack in flash |
| `rp/src/duke/` | The Build engine's renderer (`r_engine.c`, `r_draw.c` from `Engine/src`), its walls in flash with the changed ones in RAM, its tiles in flash at full or half size, and its palette's shades made as they are used (`r_main.c`) |
| `rp/src/duke/r_planes.c` | With planes: the ROTATE records drawn over the view, and the view turned into the screen's 8 planes, or dithered into an ST's 4 through PALETTE (`r_planes4`) |

The RP2040's 264 KB of RAM is tight. 64 KB of it is the cartridge window
the TT reads, whose two unread holes hold some of the renderer's tables.
A 96 KB arena (`rp/src/include/md_arena.h`) holds the tiles' table while
a level's pack is made. While frames are drawn, it holds the level's
sectors, the walls that have changed and the pals' shades, sized to the
level. The renderer's own tables are sized from the demos: 384 walls in
view, where DEMO1 to DEMO3 want 81 at most, and room for 12 of the
sprites' clipping edges a column, where they want under 5. A frame past
them leaves walls out or clips sprites less, and the SidecarT line in
`BENCH.LOG` says "ran out of" a non-zero value.

## Testing without hardware

The firmware also builds for [EmuMD](https://github.com/neilrackett/emumd),
which runs Multi-device firmware in its own build of Hatari. EmuMD is a
submodule in `emu/emumd`; `mdfw.ini` says how to build the firmware for
it.

```sh
cd sidecart
emu/emumd/tools/mdfw hatari   # once: EmuMD's Hatari
emu/emumd/tools/mdfw build    # build/duke3d-accelerator.mdfw
```

From the repository's root, `tools/emumd_bench.sh NAME "ARGS"` runs
`dist/DUKE3D.TOS` with it headless, as `tools/hatari_bench.sh` runs it
without, for example
`tools/emumd_bench.sh demo3 "/dDEMO3.DMO +bench=1 +frames=120 +dump=100"`.
EmuMD's RP2040 takes no time to draw, and its flash none to write, so it
shows that the pictures are right, not how fast they come; the Atari's
own times are right. Nor does it use the RP2040's linker script, so only
`make build` shows whether the firmware fits the RP2040's RAM.

## Licence

Each of the firmware's files says its own licence: most are
GPL-3.0-or-later, from the Quake and ROTT Accelerators, md-doom and the
SidecarTridge microfirmware templates, and the protocol header and the
renderer's glue are GPL-2.0-or-later, as the game's port includes them. The renderer in `rp/src/duke/` is
the game's Build engine, "Build Engine & Tools" Copyright (c) 1993-1997
Ken Silverman, under his BUILD licence (`BUILDLIC.TXT`), as the
engine in `Engine/src` is. The SD card's driver and FatFs are Carl
Kugler's
[no-OS-FatFS-SD-SDIO-SPI-RPi-Pico](https://github.com/carlk3/no-OS-FatFS-SD-SDIO-SPI-RPi-Pico),
Apache-2.0, a submodule in `fatfs-sdk`.
