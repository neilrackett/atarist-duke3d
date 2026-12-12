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
| `+bench=N`, `+frames=N`, `+check`, `+dump=N` | the timedemo: a demo (`/dDEMO3.DMO`) played N tics a frame, the times to `BENCH.LOG` |

`tools/hatari_bench.sh` runs a timedemo in Hatari, and
`tools/emumd_bench.sh` the same with the Duke3D Accelerator, in EmuMD.

## How fast

The shareware `DEMO3.DMO`'s first 120 frames, one tic a frame, in Hatari
2.6 (cycle-exact, EmuTOS 1.4), in ms a frame and frames a second:

| | full detail | low detail | low, with the Duke3D Accelerator |
| --- | --- | --- | --- |
| TT, 32 MHz, TT-RAM | 209.1 (4.8) | 167.6 (6.0) | 78.3 (12.8) |
| Falcon, 16 MHz, no fast RAM | | 424.3 (2.4) | 190.2 (5.3) |
| STE, 8 MHz | | 5,985 (0.17) | 2,191 (0.46) |

With the accelerator, a TT's frame is the game's logic (12.4 ms a tic),
the view's copy and records (18.8 ms), the weapon and status bar (15 ms),
STDL's conversion to the screen (22 ms) and the rest of its work (10 ms).

The whole of `DEMO2.DMO` runs at 85.7 ms a frame (11.7 fps) on a TT with
the accelerator, and the whole of `DEMO1.DMO` at 116.5 (8.6). DEMO1's
player dies two thirds of the way through, and a dead player's view is
tilted. The accelerator draws a tilted view at 160 by 160, as the game's
own low detail does, and the TT turns it onto the screen with
`rotatesprite`, at about 85 ms a frame.

A real TT takes about 2.3 times as long as Hatari's (STDL's CPUCHK, from a
real machine), so:

- **Standalone**, a real TT plays at 2 to 3 frames a second in low
  detail.
- **With the Duke3D Accelerator**, about 5 to 6 in the timedemo.
- **The logic is the limit.** In play, the game runs a tic for every 1/30 s that passes, and a real
  TT's 28 ms of logic a tic is most of that. Where the logic and the
  drawing can't keep up, the game slows down rather than dropping
  frames. Drawing the view elsewhere doesn't change the logic.
- **The ST runs.** On an ST, the logic alone is 216 ms a tic (6.5 times real
  time), and the weapon, status bar and conversion take about 1.5 s more
  a frame. So an ST runs the game, with or without the accelerator, but
  it can't play it.

No real Falcon has been timed: Hatari's Falcon is its TT at half the clock.

## The realistic limit

What was done for the TT's own speed, each measured in the timedemo:
- the column and span loops in 68030 assembler;
- divides and multiplies inline;
- slope floors in integers;
- the structs packed as the 68030 reads them best;
- the CON interpreter's and `badguy`'s lookups made tables;
- low detail.

What is left is spread thin:
- **Logic:** about a third of a frame, across the actors, effectors and the CON
  interpreter.
- **The screen:** the conversion to planes is STDL's, already in
  assembler, and STDL's pairs conversion for the doubled view was tried and was
  slower here.

The Duke3D Accelerator takes the view, the largest part, off the
Atari, and doubles the frame rate. Taking more off it means the game
itself on the RP2040, as MD/DOOM runs Doom. Duke's state (4,096 sprites,
8,192 walls, its CON code and actors) is several times the RP2040's
RAM, which is why the accelerator draws and the Atari plays. That makes
about 12 frames a second in Hatari's TT, 5 to 6 on a real one, the
practical ceiling of this design.

## Known limits

- **With the accelerator:**
  - no mirrors and no SE40 rooms over rooms;
  - the view is one frame behind the game;
  - most tiles go to the RP2040 at half size: a level wants about 2 MB of art, and its flash has about 790 KB for it;
  - views taller than 200 rows (320x240 with a large view) are drawn by the Atari;
  - a tilted view (when the player is dead, hit or looking aside) is drawn at 160 by 160 and turned by the Atari, which is coarser and slower than the usual view;
  - the RP2040's RAM holds 384 walls in view, where the demos want 81 at most. A frame past that leaves walls out, and `BENCH.LOG`'s SidecarT line says it "ran out of" something.
- **No sound or music:** they are stubbed out.
- **The ST build** shows the screen in 16 colours from STDL's experimental
  68000 add-on, and its chunky frames (`+dump`) show stray magenta where
  the TT's don't; not looked into, as an ST can't play the game.
