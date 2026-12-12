# Duke Nukem 3D on the Atari TT, Falcon and ST

The `atarist` branch ports Belgian Chocolate Duke3D to the Atari ST family
through STDL's SDL2 add-on (`extern/stdl`), with an optional Duke3D
Accelerator for a SidecarTridge Multi-device that draws the 3D view
([sidecart/README.md](../sidecart/README.md)).

## Builds

```sh
STCMD_NO_TTY=1 stcmd make -f Makefile.atari              # dist/DUKE3D.TOS, TT and Falcon (68030)
STCMD_NO_TTY=1 stcmd make -f Makefile.atari MACHINE=st   # dist/DUKE3DST.TOS, any ST (68000)
```

Put `DUKE3D.GRP` beside the program. Arguments go on the command line or
in `DUKEARGS.TXT`. The port's own start with `+`:

| | |
| --- | --- |
| `+detail=0` | low detail: the view drawn half as wide and doubled across |
| `+nosidecart`, `+scsync` | leave the Duke3D Accelerator alone; wait for each of its frames |
| `+scchunky`, `+scsmall=N` | on a TT or a Falcon, send the accelerator's view as pixels, as on an ST; draw pictures of at most N pixels over its view on the Atari (2,400; 0 for none) |
| `+bench=N`, `+frames=N`, `+check`, `+dump=N` | the timedemo: a demo (`/dDEMO3.DMO`) played N tics a frame, the times to `BENCH.LOG` |

`tools/hatari_bench.sh` runs a timedemo in Hatari, and
`tools/emumd_bench.sh` the same with the Duke3D Accelerator, in EmuMD.
In play, outside the timedemo, `BENCH.LOG` gets a line every 64 frames
(or 10 s): the frame's time, its tics and their logic, so a real
machine can be timed as it plays (`/v1 /l1` starts E1L1).

## How fast

The shareware `DEMO3.DMO`'s first 120 frames, one tic a frame, in Hatari
2.6 (cycle-exact, EmuTOS 1.4), in ms a frame and frames a second:

| | full detail | low detail | with the Duke3D Accelerator |
| --- | --- | --- | --- |
| TT, 32 MHz, TT-RAM | 209.1 (4.8) | 167.6 (6.0) | 51.2 (19.5) |
| Falcon, 16 MHz, no fast RAM | | 424.3 (2.4) | 121.5 (8.2) |
| STE, 8 MHz | | 5,985 (0.17) | 2,191 (0.46) |

The accelerator's times are from EmuMD, whose RP2040 takes no time: on
real hardware the RP2040 draws a frame while the Atari runs the next, so
its time is hidden unless it is the longer.

On a TT or a Falcon, the accelerator sends the view as the screen's own
8 planes, and the Atari copies them to the screen with no conversion
([sidecart/README.md](../sidecart/README.md)). A TT's frame is then the
game's logic (12.3 ms a tic), the frame's records and `animatesprites`
(7.6 ms), the copy of the planes (8.9 ms), marking the small pictures
it draws over the view and laying them over the planes (5.2 ms), the
status bar and the rest of `displayrest` (5.2 ms), and the rest of its
work. Sending the
view as pixels for the Atari to convert, as before (`+scchunky`), took
78.3 ms a frame. An ST's 16 colours have no room for the planes' 256,
so an ST still converts.

The whole demos on a TT with the accelerator:

| | as pixels (`+scchunky`) | as planes |
| --- | --- | --- |
| `DEMO1.DMO`, 2,164 frames, 1,411 of them tilted | 116.5 (8.6) | 45.6 (21.9) |
| `DEMO2.DMO`, 1,952 frames | 85.7 (11.7) | 48.9 (20.5) |
| `DEMO3.DMO`, 1,582 frames | | 38.6 (25.9) |

DEMO1's player dies two thirds of the way through, and a dead player's
view is tilted: the RP2040 turns that onto its view too.

### In play

The timedemo runs one tic a frame. In play the game owes a tic for every
1/30 s, but it takes one in only when `faketimerhandler` runs, one a
call, and runs those before the next frame. The engine calls it as it
draws:

- **The Atari drawing the view:** it is called many times a frame, so
  the game keeps time and drops frames, as long as a tic's logic fits in
  1/30 s.
- **With the accelerator, as planes:** the Atari's engine draws almost
  nothing, so it is called about once a frame and the game runs one tic
  a frame. Where a frame takes longer than 1/30 s, the game slows down
  rather than dropping frames, and plays as the timedemo does. In
  Hatari, standing in E1L1: the TT draws 35.9 frames a second at the
  game's full speed; the Falcon 15.0, at half of it.

A real TT is slower than Hatari's. STDL's CPUCHK, from a real machine,
says 2.27 times as long. The Quake Accelerator's TT port took about 1.45
times as long on a real TT as in EmuMD. So with the accelerator a real
TT would play at about 9 to 18 frames a second, as the demos run, with
the game at 30 to 60% of its speed.

Keeping time instead would cost frames: the logic is 12 to 19 ms a tic
in Hatari, 18 to 43 ms on a real TT, so a busy scene might not keep up
with 30 tics a second at all.

- **Standalone**, a real TT plays at 2 to 3 frames a second in low
  detail.
- **With the Duke3D Accelerator**, the Atari's part of a frame besides
  the logic is 40 to 70% less than it was, and the logic is now a
  quarter to two fifths of a frame.
- **An ST runs the game, but can't play it.** It needs 4 MB: with 2 MB
  TOS says there is not enough memory. With 4 MB, 192 KB is left for the
  art cache, so it loads tiles from the disk as it goes. In Hatari's
  STE, standing in E1L1 in low detail, a tic's logic is 124 ms, nearly
  four times the 1/30 s it has. The game runs about 86 tics between
  pictures, a picture every 15 s, at a fifth of its speed. With the
  accelerator, a picture every 4.2 s, 28 tics apart, still at a fifth
  of its speed. A plain 8 MHz ST runs it too. Its screen has 16 colours,
  chosen by STDL from those on the screen, and STDL's ST path is meant
  for testing, not for play.

No real Falcon has been timed: Hatari's Falcon is its TT at half the
clock.

## The realistic limit

What was done for the TT's own speed, each measured in the timedemo:
- the column and span loops in 68030 assembler;
- divides and multiplies inline;
- slope floors in integers;
- the structs packed as the 68030 reads them best;
- the CON interpreter's and `badguy`'s lookups made tables;
- low detail.

With the accelerator, the Atari no longer draws or converts the view.
What is left of its frame:
- **Logic:** 12 to 19 ms a tic in Hatari, across the actors, effectors,
  clipping and the CON interpreter, a quarter to two fifths of a
  frame.
- **The copy:** 64,000 bytes of planes a frame into ST-RAM, 8.9 ms,
  already in `movem.l` runs.
- **The text:** the small pictures the Atari draws sharp, 2 to 5 ms a
  frame. `+scsmall=0` sends them to the RP2040 too, at half size, for
  about 9 ms less in DEMO1.
- **Its own work:** the records, `animatesprites`, the status bar.

Taking the logic off the Atari means the game itself on the RP2040, as
MD/DOOM runs Doom. Duke's state (4,096 sprites, 8,192 walls, its CON
code and actors) is several times the RP2040's RAM, which is why the
accelerator draws and the Atari plays. So the drawing is close to as
cheap as this design makes it: the logic is the limit, and making it
faster is the next step for play on a real TT. On an ST, the logic alone
is several times too slow, whatever draws the view.

## Known limits

- **With the accelerator:**
  - no mirrors and no SE40 rooms over rooms;
  - the view is one frame behind the game;
  - most tiles go to the RP2040 at half size: a level wants about 2 MB of art, and its flash has about 790 KB for it;
  - on a TT or a Falcon, the view is drawn at 160 by 100, each pixel two by two of the screen's, and so are the weapon and the other large or translucent pictures over it; the small ones, the text among them, the Atari draws at full size;
  - the menus, the help, the console, the automap, a camera's view and views taller than 200 rows (320x240 with a large view) go back to pixels, which the Atari converts, or to the Atari's own drawing;
  - the RP2040's RAM holds 384 walls in view, where the demos want 81 at most, and 60 pictures over the view, where they want 40. A frame past that leaves walls or pictures out, and `BENCH.LOG`'s SidecarT line says it "ran out of" something;
  - the pack holds the tiles the level's sprites can show and those play spawns (`spawned[]` in `Game/src/sc_duke.c`), but a tile the game picks that neither has is drawn as nothing ("ran out of 0008"): two unnamed ones, 13 times in DEMO2.
- **No sound or music:** they are stubbed out.
- **The ST build** shows the screen in 16 colours from STDL's experimental
  68000 add-on, and its chunky frames (`+dump`) show stray magenta where
  the TT's don't; not looked into, as an ST can't play the game.
