# Duke Nukem 3D on the Atari TT, Falcon and ST

The `atarist` branch ports Belgian Chocolate Duke3D to the Atari ST family
through STDL's SDL2 add-on (`extern/stdl`), with an optional Duke3D
Accelerator for a SidecarTridge Multi-device that draws the 3D view
([sidecart/README.md](../sidecart/README.md)).

## Builds

```sh
STCMD_NO_TTY=1 stcmd make -f Makefile.atari              # dist/DUKE3D.TOS, TT and Falcon (68030)
STCMD_NO_TTY=1 stcmd make -f Makefile.atari MACHINE=st   # dist/DUKE3DST.TOS, any ST (68000)
tools/pgo.sh                                             # dist/DUKE3DP.TOS, TT and Falcon, gcc 13 + LTO + PGO
make -f Makefile.atari emu                               # on the host: built, and played in EmuMD on a TT
```

`make -f Makefile.atari emu` builds the program in stcmd and the
accelerator's firmware for EmuMD, and plays the game in EmuMD's Hatari,
in a window, on a TT with the accelerator (`tools/emumd_run.sh`):
`EMU_ARGS="/v1 /l1"` starts E1L1, `EMU_MACHINE=falcon` plays on a
Falcon, `MACHINE=st EMU_MACHINE=megaste` the ST's program on a Mega STE,
and `EMU_PROG=dist/DUKE3DP.TOS` the PGO build. Its drive C: and SD card
are in `tmp/emu/play`, kept between runs.

`DUKE3DP.TOS` is the faster program for a TT or a Falcon ("How fast"
and "The game logic", below). `tools/pgo.sh` builds it with gcc 13 (the toolkit's
`m68k-atari-mintelf`), records a profile as it plays DEMO1 and DEMO2 in
Hatari, and with the Duke3D Accelerator in EmuMD, and builds it again
with that. `DUKE3D.TOS`, from gcc 4.6, is the reference the checks below
compare with.

Put `DUKE3D.GRP` beside the program. Arguments go on the command line or
in `DUKEARGS.TXT`. The port's own start with `+`:

| | |
| --- | --- |
| `+detail=0` | low detail: the view drawn half as wide and doubled across |
| `+halfrows=N` | without the accelerator, on a TT or a Falcon: draw half the view's rows, each shown twice: never (0, the default), while it moves (1), which is faster, or always (2): "The Atari's own view", below |
| `+nosidecart`, `+scsync` | leave the Duke3D Accelerator alone; wait for each of its frames |
| `+catchup=N` | run up to N tics a frame to keep the game's time, the rest dropped (4; with the accelerator 2 on a TT or a Falcon and 1 on an ST; 0 for no limit): "In play", below |
| `+scchunky`, `+scsmall=N` | on a TT or a Falcon, send the accelerator's view as pixels, as on an ST; draw pictures of at most N pixels over its view on the Atari (2,400; 0 for none) |
| `+bench=N`, `+frames=N`, `+skip=N`, `+check`, `+dump=N` | the timedemo: a demo (`/dDEMO3.DMO`) played N tics a frame, the times to `BENCH.LOG`; for N frames; from tic N on; each tic's state and each frame's picture, as the screen shows it, hashed; frame N to a file |
| `+nodraw`, `+state=N` | the timedemo draws nothing, for the logic's time alone; the state `+check` hashes, after tic N, as text in `STATE.TXT` |
| `+sound`, `+nosound` | sound effects on or off: on by default on a TT or a Falcon, off in the timedemo and in `DUKE3DST.TOS` ("Sound", below) |
| `+fxtest=N[,N]`, `+fxcheck` | play sounds N (their numbers in `SOUNDS.CON`), 2.5 s apart, as the game starts; check the mixer's assembler against its C and time both |

`tools/hatari_bench.sh` runs a timedemo in Hatari, and
`tools/emumd_bench.sh` the same with the Duke3D Accelerator, in EmuMD.
`tools/logic_bench.sh NAME base` times the game logic alone, all three
demos with `+nodraw +check`, and says whether each played the same game
as the run named `base`. `tools/test/view030.sh` checks the assembler
that draws and converts the Atari's own view against C.
In play, outside the timedemo, and in a demo played in real time,
`BENCH.LOG` gets a line every 64 frames (or 10 s): the frame's time,
its tics and their logic, so a real machine can be timed as it plays
(`/v1 /l1` starts E1L1).

## How fast

The shareware `DEMO3.DMO`'s first 120 frames (30 on an STE and a Mega
STE without the accelerator, from `DUKE3DST.TOS`), one tic a frame, in
Hatari 2.6 (cycle-exact, EmuTOS 1.4), in ms a frame and frames a second:

| | full detail | low detail | with the Duke3D Accelerator |
| --- | --- | --- | --- |
| TT, 32 MHz, TT-RAM | 173.3 (5.8) | 126.0 (7.9) | 35.8 (28.0) |
| TT, `DUKE3DP.TOS` | 167.7 (6.0) | 122.7 (8.1) | 35.5 (28.1) |
| Falcon, 16 MHz, no fast RAM | 414.0 (2.4) | 316.8 (3.2) | 85.5 (11.7) |
| Falcon, `DUKE3DP.TOS` | | 312.6 (3.2) | 88.6 (11.3) |
| STE, 8 MHz | | 3,866 (0.26) | 260.7 (3.8) |
| Mega STE, 16 MHz with its cache | | 2,120 (0.47) | 155.7 (6.4) |

With `+halfrows=1`, which draws half the view's rows while it moves,
`DUKE3D.TOS` takes 139.7 ms in full detail and 104.1 in low on a TT, and
341.5 and 263.5 on a Falcon. The accelerator's view has all its rows
either way.

Before "The Atari's own view", below, a TT took 205.3 and 163.2 ms a
frame and a Falcon 414.4 in low detail, and with the accelerator a TT
38.4, a Falcon 92.0, an STE 267.2 and a Mega STE 160.1. The parts of a
frame given below for the accelerator are from then.

The accelerator's times are from EmuMD, whose RP2040 takes no time: on
real hardware the RP2040 draws a frame while the Atari runs the next, so
its time is hidden unless it is the longer.

On a Falcon with the accelerator, `DUKE3DP.TOS` is 1 to 2% faster over
DEMO2 and DEMO3 whole (110.8 and 84.7 ms a frame, against 112.2 and
86.2) and 8% in play ("In play", below), but 4% slower in these 120
frames, where the Atari draws more small pictures over the view. A
Falcon runs its code from ST-RAM at 16 MHz, where the loops PGO unrolls
cost more in cache misses than on a TT: gcc 13's merging of those
pictures (below) takes 9.4 ms a frame there, gcc 4.6's 7.8. The merge
goes two planes to a long, and copies a group to the doubled line as
four longs from registers, where gcc 13 had made a call to `memcpy` of
each group.

On a TT or a Falcon, the accelerator sends the view as the screen's own
8 planes, and the Atari copies them to the screen with no conversion
([sidecart/README.md](../sidecart/README.md)). A TT's frame is then:
- the game's logic, 10.7 ms a tic (10.2 in `DUKE3DP.TOS`);
- the frame's records and `animatesprites`, 6.4 ms;
- the copy of the planes, 8.3 ms;
- marking the small pictures it draws over the view and laying them
  over the planes, 4.2 ms;
- the status bar and the rest of `displayrest`, 4.4 ms;
- and the rest of its work.

Sending the view as pixels for the Atari to convert, as before
(`+scchunky`), took 78.3 ms a frame.

On an ST's 16 colours, the accelerator sends an ST's own 4 planes, as
atarist-rott's accelerator does:
- The Atari chooses the 16 colours from those on the screen: those the
  RP2040's frames drew, and those of the status bar. It sends the RP2040
  each of the palette's 256 colours as a dither of two of them
  (PALETTE), and gives STDL the same 16 for the rest of the screen.
- The RP2040 draws the view at 160 by 100, the weapon and the large
  pictures over it, and dithers it into planes, each pixel two of the
  screen's across.
- The Atari copies the planes to the screen as they are, each row to two
  lines, into a box of the screen STDL leaves to it
  (`STDL_SDL2_SetOwnBox`). The small pictures it draws over them, the
  text mostly, are laid over again from the last frame's where they are
  the same.
- STDL converts only what changed outside the view, and when nothing
  outside it was drawn on, copies none of it.

So an ST converts nothing of the view either. A Mega STE's frame is then:
- the game's logic, 76.0 ms a tic;
- the frame's records and `animatesprites`, 27.6 ms;
- the copy of the planes, 12.1 ms, 10 of it the copy itself at the
  bus's speed;
- the small pictures over the view, 3.2 ms;
- the status bar and the rest of `displayrest`, 14.8 ms;
- STDL's conversion of the rest of the screen, 3.0 ms;
- and the rest of its work: sending the frame, the presents, and TOS.

Three things take 8.5 ms off a Mega STE's frame and 14 off an STE's:
- Build's 64-bit multiplies (`mulscale`, `dmulscale`) are one inline
  `muls.w` when both factors fit 16 bits, as in most of
  `animatesprites`' and the moving sectors' (`rotatepoint`), where the
  call to `m68k_smul64` cost some 300 cycles, most of it the call: 8.3
  ms a frame of them on a Mega STE, 3.5 now.
- The walls in and beside the view are checked for changes a sector's
  run at a time (`sc_walls_changed`, `Game/src/sc_cart.S`), each wall
  read in one `movem.l` and hashed as before: 26 µs a wall on a Mega
  STE, against 41 for a call each.
- The art cache's blocks are multiples of 16 bytes again ("The game
  logic"): 1.7 ms a frame on a Mega STE, 3.1 on an STE.

And four more take 12.2 ms off a Mega STE's frame (172.3 to 160.1) and
21.4 off an STE's (288.6 to 267.2):
- The collision's 32-bit multiplies (`clipmove`, `getzrange`,
  `raytrace` and the tests they call), mostly of coordinates'
  differences, are one inline `muls.w` when both factors fit 16 bits
  (`MUL32`), where gcc 4.6 calls `__mulsi3`, 529 times a frame. And
  `scale()` is one call (`m68k_scale`), whose division takes one digit
  when the quotient fits 16 bits, as the collision's mostly do: 3.1 ms
  a frame on a Mega STE, the logic 82.3 ms a tic to 78.9.
- The text over the view is checked against the last frame's before
  `rotatesprite` is called for it (`sc_held`), and `st_make`, which
  chooses an ST's 16 colours again, stops weighing a pen once it is as
  far as the next nearest: 5.4 ms.
- With the accelerator, a level's load reads none of the view's tiles,
  which the ST would only push out of its cache again (DEMO3 whole read
  306 KB of tiles, against 2.2 MB), and the art cache is twice the size
  ("An ST's RAM", below): 3.7 ms.

Without the accelerator, the last four take 12% off an STE's frame and
14% off a Mega STE's (from 4,558 and 2,540 ms). The three before took a
quarter off, the same frames, all of it from the cache's blocks: the
multiplies alone made it 0.4% longer on an STE, the renderer's seldom
fitting 16 bits, and 2.4% on a Mega STE, most of that its cache meeting
the code laid out differently (with the renderer's multiplies as
before, it was longer still). A TT's and a Falcon's are 1% shorter.

Sent as pixels for the Atari to convert, as an ST did before
(`+scchunky`, in low detail), these 120 frames take 2,369 ms on an STE
and 1,287 on a Mega STE, whose frame was 624 ms taking the view in and
176 converting the screen; as planes, 267.2 and 160.1.

Duke also sets the palette again every frame an explosion is in sight,
which on an ST cost a new 16 colours and STDL's pass over the palette,
18 ms on a Mega STE: a palette the same as the last is now skipped.

The whole demos on a TT with the accelerator:

| | as pixels (`+scchunky`), before "The game logic" | as planes | as planes, `DUKE3DP.TOS` |
| --- | --- | --- | --- |
| `DEMO1.DMO`, 2,164 frames, 1,411 of them tilted | 116.5 (8.6) | 39.5 (25.3) | 38.8 (25.8) |
| `DEMO2.DMO`, 1,952 frames | 85.7 (11.7) | 42.3 (23.6) | 40.8 (24.5) |
| `DEMO3.DMO`, 1,582 frames | | 33.1 (30.2) | 31.7 (31.5) |

DEMO1's player dies two thirds of the way through, and a dead player's
view is tilted: the RP2040 turns that onto its view too.

### The Atari's own view

Without the accelerator, on a TT or a Falcon, in ms a frame in Hatari's
TT over 40 frames from four places in the demos, before December 2026's
work on it, after, and after with `+halfrows=1`:

| | low detail | | `+halfrows=1` | full detail | | `+halfrows=1` |
| --- | --- | --- | --- | --- | --- | --- |
| DEMO1, from tic 300 | 142.6 | 115.3 | 98.3 | 170.6 | 155.1 | 129.7 |
| DEMO1, from tic 600 | 136.7 | 113.3 | 89.8 | 164.0 | 152.4 | 117.1 |
| DEMO2, from tic 1200 | 174.2 | 138.2 | 116.9 | 219.8 | 183.9 | 153.2 |
| DEMO3, from tic 700 | 130.8 | 101.1 | 82.5 | 155.4 | 136.2 | 107.7 |

- **Straight onto the planes.** The view stays in the buffer the engine
  draws it in, at half the width in low detail, and
  `Engine/src/viewc2p_030.S` turns that into the planes of the page about
  to be shown, each pixel to the two columns, and the lines, it covers.
  Doubling it out and converting the screen's every pixel took 36 ms, and
  this takes 11 to 15. What the game draws over the view it draws in its
  own pixels at full size as ever: only the 16-pixel groups under that
  are doubled out first, and converted from there
  (`Engine/src/halfview.c`).
- **Half the rows while it moves**, with `+halfrows=1`; the default is
  every row. From one frame to the next, a view that moves is drawn in
  half its rows, each shown twice, so the walls' columns are half as long
  and the floors have half the spans. Once it has stood still for a
  quarter of a second it is drawn whole. The weapon, the text and the
  status bar keep all their rows. It takes 17 to 24 ms off a frame in low
  detail and 25 to 35 in full.
- **A column at a time.** The engine set up walls and sprites in groups
  of four columns, for a loop that drew four at once on a Pentium, where
  the 68030's draws one at a time. `Engine/src/wall_030.S` sets up a
  column and draws it, for walls and slopes, all of it in the 256-byte
  instruction cache, and `d030_spritecols` (`draw_030.S`) does that for a
  sprite that isn't turned: the weapon, and the text, where a message on
  the screen had cost 10 ms a frame.
- **Floors and ceilings** (`flatscan`) skip a column where no span starts
  or ends, as most are.

With every row drawn, every frame of those four stretches is the one
drawn before, in both details on a TT and in full detail on a Falcon.

### In play

The timedemo runs one tic a frame. In play the game owes a tic for every
1/30 s, but it takes one in only when `faketimerhandler` runs, one a
call, and runs those before the next frame. The engine calls it as it
draws:

- **The Atari drawing the view:** it is called many times a frame, so
  the original kept time whatever the frames took, running every tic owed
  before the next one. Where a tic's logic takes most of 1/30 s, that is
  a dozen tics or more between two frames. So a frame runs 4 at most
  (`+catchup=N`), and past that the game slows down. The tics dropped
  leave their input to the last one kept, so that a short press counts.
- **With the accelerator, as planes:** the Atari's engine draws almost
  nothing, so it is called about once a frame, and the game would run
  one tic a frame, slowing down wherever a frame takes longer than
  1/30 s. So before the logic the game takes in every tic it owes, up
  to `+catchup=N` a frame, and past that drops the rest of what it owes
  and slows down. N is 2 there on a TT or a Falcon and 1 on an ST, where a
  tic's logic alone takes longer than 1/30 s; 0 takes in as many as it
  owes, up to a second's.

A demo played in real time (`/dDEMO3.DMO` without `+bench`) takes the
same N, and `BENCH.LOG` gets its lines as in play. In Hatari, with
`DUKE3D.TOS` (`DUKE3DST.TOS` on the Mega STE) and the accelerator, frames
a second and the game's speed, standing in E1L1 for 20 minutes and over
the demos:

| | `+catchup=1` | `+catchup=2` | `+catchup=0` |
| --- | --- | --- | --- |
| TT, E1L1 | 46.1, 100% | 46.1, 100% | 46.1, 100% |
| TT, DEMO3 | 31.4, 95% | 30.7, 100% | 30.7, 100% |
| TT, DEMO2 | 22.5, 74% | 19.0, 98% | 18.7, 100% |
| Falcon, E1L1 | 18.8, 63% | 13.0, 87% | 9.2, 100% |
| Falcon, DEMO3 | 12.8, 43% | 8.9, 60% | 1.4, 94% |
| Falcon, DEMO2 | 9.0, 30% | 6.3, 42% | 0.7, 67% |
| Mega STE, E1L1 | 9.5, 32% | 6.2, 42% | |

With no limit, where a tic's logic takes longer than 1/30 s (the
Falcon's, 33 and 47 ms in DEMO3 and DEMO2), each frame owes more tics
than the last, until it runs a second's and draws a frame about once a
second. A limit of 2 keeps most of the frames and most of the speed.

A real TT is slower than Hatari's. STDL's CPUCHK, from a real machine,
says 2.27 times as long; the Quake Accelerator's TT port took about 1.45
times as long on a real TT as in EmuMD; TTDOOM's compiled game logic,
2.0 times. Taking a frame's time as its other work plus the logic of
the tics it runs gives the Falcon's frames a second with N of 2 from
those with N of 1, within 2% of what was measured. At 2.0 times
Hatari's TT, a real TT would then play at about (frames a second, the
game's speed):

| | `+catchup=1` | `+catchup=2` | `+catchup=0` |
| --- | --- | --- | --- |
| E1L1, standing | 20, 68% | 15, 100% | 15, 100% |
| DEMO3 | 15, 51% | 11, 76% | 7, 100% |
| DEMO2 | 11, 37% | 8, 55% | about 1 |

- **Standalone**, Hatari's TT draws 7.3 frames a second in DEMO3 in low
  detail, where it drew 5.4, the game at 83% of its speed (8.8 frames and
  88% with `+halfrows=1`). A real TT is nearer to Hatari's Falcon, which
  has little of 1/30 s left after a tic's logic (30 ms). Over the first
  minute of the demos in low detail that plays at:

  | | `+catchup=2` | `+catchup=4` | `+catchup=6` | `+catchup=0` | before, no limit |
  | --- | --- | --- | --- | --- | --- |
  | DEMO3 | 3.0, 19% | 2.6, 32% | 2.2, 42% | 0.8, 66% | 0.5, 71% |
  | DEMO3, `+halfrows=1` | 3.7, 24% | 3.0, 38% | 2.4, 46% | 0.9, 68% | |
  | DEMO2 | | 2.4, 30% | | 0.7, 54% | |
  | DEMO2, `+halfrows=1` | | 2.6, 33% | | 0.7, 56% | |

  By the sum above, a real TT would draw a little over 3 frames a second
  in DEMO3, the game a little under half its speed, where it drew one or
  two.
- **With the Duke3D Accelerator**, the Atari's part of a frame besides
  the logic is 40 to 70% less than it was, and the logic is now a
  quarter to a third of a frame.
- **An ST plays the game with the accelerator, slowly.** It needs 4 MB:
  with 2 MB TOS says there is not enough memory. With 4 MB, 448 KB is
  left for the art cache ("An ST's RAM"), so it loads tiles from the
  disk as it goes. In Hatari, standing in E1L1, a tic's logic is 84 to
  96 ms on an STE and 51 to 57 on a Mega STE, about 2.7 and 1.6 times
  the 1/30 s it has. Without the accelerator, an STE in low detail
  takes 4 s to draw a picture. With it, the game runs one tic a frame: an STE
  draws 5.7 frames a second and a Mega STE 9.2, the game at 19% and at
  31% of its speed (`+catchup=2`: a Mega STE 6.2, at 42%). A plain
  8 MHz ST runs it as an STE does. Its
  screen has 16 colours ("Known limits").

No real Falcon has been timed: Hatari's Falcon is its TT at half the
clock.

### Loading

From `main()` to the logos, and E1L1's load (`/v1 /l1`, from `newgame`
to its first frame), in Hatari with the accelerator and the GRP on its
card already:

| | to the logos | E1L1's load |
| --- | --- | --- |
| TT, before | 30.2 s | 8.2 s |
| TT, now | 2.3 s | 1.9 s |
| Mega STE, before | 197 s | 44.1 s |
| Mega STE, now | 12.4 s | 12.0 s |

Since those runs the nr_ logo (`Game/src/nr_logo.c`) has stood there
for 3 s before the game's, from the screen's mode being set, after all
that the console says: 2.9 s more on a TT and 1.9 s on a Mega STE, which
has some of its loading still to do then. Not in the timedemo.

- **The CONs' compile** (`Game/src/gamedef.c`) looked each name and
  number up by comparing it with all 112 key words and then every label
  so far, 1,794 of them in the end: 25 s of the TT's 30 and 181 s of the
  Mega STE's. Hashes find them now, and a table answers `isaltok` and a
  short parse replaces `atol`: 1.0 s and 6.4 s. The compiled script, the
  labels and everything else the compile sets are byte for byte as
  before, and the demos' tics and frames hash the same.
- **The GRP's small reads** go through a 4 KB buffer (`kread`). The
  art's headers, the tables and the maps are read a field at a time,
  12,800 reads before the logos and 55,000 more for E1L1, and each was
  about ten GEMDOS calls: a seek, the read, and mintlib's `isatty` twice.
  Hatari's hard disk costs nothing, so a real disk gains more than these
  times show.
- **The map's CRC** (`crc16`, for multiplayer) is from a table, not a
  bit at a time: 0.6 s of the TT's level load.
- **mintlib's `time()`**, which its stdio calls (through `fstat`) for
  every line printed, takes 11 ms on the TT in its `mktime`: the port
  has its own, from TOS's clock (`Engine/src/filesystem.c`). And the
  three quarters of a second the original waits after printing the
  setup file's name is gone.

- **STDL measured the display's rate** three times, a third of a second
  each: as it started, as `STDL_SetVideoMode` began (still on the
  desktop) and once the TT's mode was set. Now twice, six frames against
  its 38,400 Hz clock where it was twenty against the 200 Hz one, a
  tenth of a second each and finer (STDL v1.40.1): 0.8 s.

## The game logic

`tools/logic_bench.sh` plays the three demos whole with nothing drawn,
hashing the game's state after every tic: each change below plays the
same game as before it, tic for tic, in all three. In Hatari's TT, ms a
tic:

| | DEMO1 | DEMO2 | DEMO3 |
| --- | --- | --- | --- |
| before | 14.92 | 19.05 | 12.70 |
| sleeping actors, SEENINEs, sound sprites | 12.69 | 18.12 | 12.11 |
| + the CON's commonest commands | 12.28 | 17.41 | 11.88 |
| + idle effectors: `DUKE3D.TOS` | 11.89 | 16.91 | 11.48 |
| the same built with gcc 13 | 12.19 | 17.14 | 11.93 |
| gcc 13 + LTO | 12.25 | 17.27 | 11.97 |
| gcc 13 + LTO + PGO: `DUKE3DP.TOS` | 10.69 | 15.44 | 10.71 |

- **Sleeping actors** (`movefta`, 60 to 180 a tic): the loop over them
  for one player is small enough for the 68030's 256-byte instruction
  cache, and an actor near the player goes to a function of its own.
- **SEENINEs** (the 115 to 143 a tic sitting unlit) with nothing to do
  go straight on, and a sound sprite (`MUSICANDSFX`) works out its
  distance only when it could start its sound.
- **The CON interpreter:** `parse()`, run 170 to 380 times a tic, saved
  ten registers at every call. The 16 commands the actors run most now
  come first, in a function that saves two, and inline their ifs; the
  rest go on to the original switch.
- **Effectors:** lights (SE12), SE13s, conveyors switched off (SE24, 34)
  and drop floors (SE31, 32) with nothing to do this tic go on before
  the loop's set-up (after it, the Falcon's logic is 4% slower). The
  second walk over every effector, for sine-wave floors (SE29), is
  skipped where the first met none and put no sprite into any list, so
  none came in (`insertspritestat` counts them): DEMO2 has 222
  effectors.
- **Interpolation** is skipped at a tic's own time (smoothratio 65536),
  where it changes nothing: as the timedemo draws, and play whenever a
  frame comes a tic or more after the last. About 1 ms a frame.
- **gcc 13, LTO and PGO** (`tools/pgo.sh`): gcc 13 alone is 1 to 4%
  slower than gcc 4.6 and with LTO 2 to 4% slower, but trained on DEMO1
  and DEMO2 it is 9 to 10% faster there, and 6.7% in DEMO3, which it
  never saw. Its drawn frames are gcc 4.6's, every one, and its frame
  2.7% shorter: DEMO3 whole, low detail, 164.5 ms against 160.1. It is
  linked against the toolkit's 68000 libraries, as gcc 4.6's build is:
  any 68030 flag picks its 68020-60 ones, which are built for an FPU
  and stop on a Falcon without one (`tools/libs68000.specs`).

Two places in 3D Realms' code where the compiler chose what the game did:
- **`RANDOMSCRAP`** passes seven random numbers to `EGS` as arguments,
  and C leaves their order to the compiler. gcc 13 with LTO, inlining
  `EGS`, drew them in another order than gcc 4.6, and DEMO3 played
  differently from tic 208. They are drawn in gcc 4.6's order now
  (`randomscrap`, actors.c). Some 25 other calls draw two or more
  random numbers in their arguments; all three demos play the same
  under every build above.
- **The RPG's recoil** read `sintable` up to 640 entries past its end
  in five frames of each reload, and moved the gun by whatever the
  linker put there: nothing in gcc 4.6's build, a pixel in gcc 13's. It
  wraps now, as the line beside it does.

And one in Chocolate Duke3D's: **the art cache** rounded each block up by
15 bytes but no longer to a multiple of 16, the mask lost in a change of
casts, so a tile of odd size left every block after it at an odd
address. A 68030 reads a word there in two goes; a 68000 stops at the
first, as an ST with more than 4 MB of ST-RAM did in the demos' LZW
tables. The blocks are multiples of 16 again.

And two that stopped `DUKE3DP.TOS` where the timedemo and play from
`/v1 /l1` never go:
- **`agecache`** ages a sixteenth of the art cache's objects every 8
  tics, from where it left off down to the first and on from the last.
  gcc 13 with PGO unrolled its loop, and after a wrap inside the unrolled
  loop its count stepped past zero, to run for 2^32 objects. The logos,
  with few objects in the cache, wrap often, and stopped there. It
  wraps between runs of its loop now, ageing the same objects.
- **The first episode's ending** read its 6 frames of the boss as 7,
  past the end of their table, and gcc 13 warned that it was free to
  compile that loop as it liked. It reads 6.

`+state=N` writes the state the hash covers after tic N to `STATE.TXT`:
two builds' at the first tic where their hashes part show what parted.
Built with `EXTRA_CFLAGS=-DLOGIC_PROF`, the timedemo also writes each
actor's, effector's and sprite type's time to `LOGPROF.TXT` and each CON
command's count to `CONPROF.TXT`.

Tried and not kept:
- **Collision on a TT.** `getzrange` and `clipmove` take 2.5 to 3.3 ms a tic
  between them, but spread over their loops, which mostly wait on
  memory as they walk the sprites and walls round an actor (about 90
  cycles a sprite in `getzrange`). Hand-written, they might give a few
  tenths of a millisecond: not worth the risk.
- **Approximations** that change the game, such as actors sleeping
  more or coarser collision. The demos, and the checks above, depend on
  the game playing as the original does.

## The realistic limit

What was done for the TT's own speed, each measured in the timedemo:
- the column and span loops in 68030 assembler;
- divides and multiplies inline;
- slope floors in integers;
- the structs packed as the 68030 reads them best;
- the CON interpreter's and `badguy`'s lookups made tables;
- low detail, half the rows while the view moves (`+halfrows=1`), and the
  view converted straight onto the screen's planes ("The Atari's own
  view");
- walls, slopes and sprites set up and drawn a column at a time;
- the game logic's idle work skipped, and gcc 13 with LTO and PGO ("The
  game logic").

With the accelerator, the Atari no longer draws or converts the view.
What is left of its frame:
- **Logic:** 10.7 to 15.5 ms a tic in Hatari with `DUKE3DP.TOS` (11.2
  to 16.7 with gcc 4.6), across the actors, effectors, clipping and
  the CON interpreter, a quarter to a third of a frame.
- **The copy:** 64,000 bytes of planes a frame into ST-RAM, 8.3 ms,
  already in `movem.l` runs.
- **The text:** the small pictures the Atari draws sharp, 2 to 5 ms a
  frame. `+scsmall=0` sends them to the RP2040 too, at half size, for
  about 9 ms less in DEMO1.
- **Its own work:** the records, `animatesprites`, the status bar.

Taking the logic off the Atari means the game itself on the RP2040, as
MD/DOOM runs Doom. Duke's state (4,096 sprites, 8,192 walls, its CON
code and actors) is several times the RP2040's RAM, which is why the
accelerator draws and the Atari plays. So the drawing is close to as
cheap as this design makes it, and the logic is the limit. "The game
logic" takes 16 to 28% off it without changing the game (10 to 20% with
gcc 4.6). What is left
is spread thin over collision, the effectors and the actors' CON code,
much of it waiting on memory, so more would mean changing how the game
plays, which the demos and the checks rule out.

On an ST with the accelerator, the view costs the Atari what it costs a
TT: a copy at the bus's speed (12 ms a frame on a Mega STE, 17 on an
STE) and no conversion. What is left is the game: its logic, 76 and 128
ms a tic on a Mega STE and an STE in DEMO3's first 120 frames, two and a
quarter to nearly four times the 1/30 s a tic has, and its own work
around the view, the frame's records with `animatesprites` (28 and 47
ms) and the status bar (15 and 24). `Engine/src/m68000_math.S` already does the
68000's multiplies and divides in fewer cycles than the compiler's
calls, and the commonest inline. So an ST plays, but at 19% (an STE) to
31% (a Mega STE) of the game's speed in play, and the logic is the
limit.

## An ST's RAM

Most STs have 4 MB, the least the game runs in, and what the program
leaves of it is the art cache: the tiles in use, the rest read from the
GRP as they are needed and pushed out again. On a 4 MB Mega STE in
Hatari (EmuTOS 1.4) the 4 MB is:
- the program's code, 931 KB, and its static data, 1,896 KB, most of it
  the map (walls 256 KB, sprites 176 KB) and the actors' state
  (`hittype`, 288 KB), sized to Duke's own limits so that any level
  loads;
- the screens, about 285 KB, the translucency table, 64 KB, and the
  shade tables, 208 KB, 200 of them the 25 that the sprites' palettes
  use;
- the art cache, 448 KB (320 KB with `+check`);
- TOS, the program's stack, and what the game asks for as it runs: in
  play the largest block left free is 32 KB.

The cache was 192 KB, and the logic check (`+check`, whose tables take
128 KB of it) stopped in DEMO1 and DEMO3: `kdfread`'s five LZW buffers,
120 KB held while it reads the demo, found no room between the tiles.
What doubled it:
- the cache's table of objects has 2,048 entries on a 68000, not 9,216
  (110 KB), where a 4 MB ST's cache holds 60 to 120 objects; with every
  entry in use a new object takes the space left over with it, rather
  than the game stopping;
- `MusicPtr`, 72,000 bytes never used, is gone, and the 32 KB a GRP not
  known reads its CRC through is given back after;
- `loadpics` steps back up to within 4 KB of what there is, where its
  64 KB steps could leave up to 60 KB out;
- the menus, the configuration and a level's loading, which a frame of
  play never runs, are compiled for size on an ST: 23 KB less code.

And 64 KB more since, 448 KB in all:
- the sprites' 25 shade tables, 8 KB each, were a `malloc` each, and
  mintlib's `malloc` takes 32 KB at a time from TOS and fits three of
  them, with their headers, in each: 288 KB for 200. They are one
  block now (`reservepalookups`, `Engine/src/engine.c`);
- `loadpics` holds back 344 KB, not 416, for the rest of the start-up
  where there is no TT-RAM, as that block and the screen's 32 KB to
  spare are then the same RAM. In play the largest block left is
  32 KB, where it was 24 KB.

The frames are as before: DEMO3's first 60 took 281.9 ms each on an
STE with the accelerator, against 281.7, as with it an ST reads few
tiles of its own.

And two things no longer stop the game on a 4 MB ST: the tilted view's
tile is the size the tilt draws (25 KB at half size, the accelerator's,
not 100 KB), and a film larger than the whole cache, as the full game's
are, is left out.

There is no swapping to a hard disk or the SidecarT's SD card. A 68000
has no MMU, so nothing can be paged out of RAM unseen, and the static
data is the game's state, which the logic reads all of each tic. The
art cache is already the part that lives on the disk. With the
accelerator, the SidecarT keeps its own copy of the level's tiles on its
SD card and draws the view from them, so the ST reads few: DEMO3
whole, its level's load included, read 306 KB with a 192 KB cache. Serving those from the SidecarT too would save little, and the
RP2040's RAM is full. Without the accelerator, a level's tiles (2 MB
for E1L1) are several times the cache: the load and DEMO3's first 10
frames read 864 KB. In Hatari the disk takes no time, but on a real one
each frame also waits for its tiles.

## Sound

The sound effects play on a mixer of the port's own,
`Game/src/audiolib/fx_atari.c`, in place of the Apogee Sound System's,
which reads each sample through a cubic in doubles and divides once a
sample a voice: library calls on a 68030 with no FPU. The DMA sound
plays a ring of 4,096 bytes of ST-RAM round and round, at 12,517 Hz,
8 bits, mono (`STDL_PlaySampleLoop`), and on each vertical blank
(`STDL_AddVBL`) the mixer clears what the DMA has played and mixes the
voices up to 512 samples (41 ms) ahead of it. So a sound is heard a
vertical blank or two after the game starts it, however long its frame
takes. The DMA's position is rounded down to a word: a Falcon's can be
odd, and the writes go two samples at a time. STDL's own audio device, filled from the game's loop, would hold
each sound back by 164 ms or more, and fall silent in any frame over
150 ms.

A voice steps through its samples at its rate times its pitch, nearest
sample, no interpolation, through a table for its volume (64 levels, as
the original's) into a sum, which a table clips to 8 bits. The game gets
8 voices; when they are all in use, a new sound takes the place of the
one with the lowest priority, the oldest of equals, as the original's
does. On a 68030 the inner loop is six instructions of assembler, and
the first voice of each vertical blank writes its samples where the
others add theirs. The clip writes two samples a word into ST-RAM. All
the game's VOCs and WAVs play: 8 and 16 bits, 5,988 to 22,050 Hz, with
their loops. Recorded in Hatari, the five tried (`KICKHIT`, `LAND02`,
`CHAINGUN`, `SHOTGUN7` at 16 bits and `BONUS` at 22,050 Hz) match their
files resampled to 12,517 Hz.

What it costs, sound off against on (`+sound`), in Hatari, in ms a frame:

| | without | with | voices at once |
| --- | --- | --- | --- |
| TT, `DUKE3D.TOS`, DEMO3's first 300 frames | 209.98 | 214.70 (+2.2%) | 1.4 |
| TT, `DUKE3DP.TOS`, its first 120 | 223.46 | 229.44 (+2.7%) | 1.8 |
| TT with the Duke3D Accelerator (EmuMD), its first 120 | 38.15 | 40.42 (+5.9%) | 4.1 |
| Falcon, `DUKE3D.TOS`, its first 60 | 546.88 | 576.49 (+5.4%) | 1.5 |
| STE, `DUKE3DST.TOS`, its first 30 | 4,497 | 6,269 (+39%) | 0.8 |

A voice's sample takes 0.73 µs on a TT (2.0 in C), 1.66 on a Falcon,
and 19 on an STE, in C. The cost follows the voices playing, which
follows the game's speed: at 26 frames a second with the accelerator, a
TT mixes three times the voices it does at 5. (Voices at once: the
samples of voices mixed over the frames' time, at 12,517 a second.)

The game logic counts the voices each sound has playing (the CON's
`ifsound`, the actors), so with sound a demo plays its pictures as
before but its state differs. The timedemo leaves sound off, so that its
times and `+check` compare with the runs above; `+sound` puts it on.
`DUKE3DST.TOS` has the mixer too, off unless `+sound`: on an STE it
made each frame 39% longer, with less than one voice playing at a time.

## Known limits

- **With the accelerator:**
  - no mirrors and no SE40 rooms over rooms;
  - the view is one frame behind the game;
  - most tiles go to the RP2040 at half size: a level wants about 2 MB of art, and its flash has about 790 KB for it;
  - the view is drawn at 160 by 100, each pixel two by two of the screen's, and so are the weapon and the other large or translucent pictures over it; the small ones, the text among them, the Atari draws at full size; on an ST, the view is dithered into the 16 colours the Atari chooses;
  - the menus, the help, the console, the automap, a camera's view and views taller than 200 rows (320x240 with a large view) go back to pixels, which the Atari converts, or to the Atari's own drawing;
  - the RP2040's RAM holds 384 walls in view, where the demos want 81 at most, and 60 pictures over the view, where they want 40. A frame past that leaves walls or pictures out, and `BENCH.LOG`'s SidecarT line says it "ran out of" something;
  - the pack holds the tiles the level's sprites can show and those play spawns (`spawned[]` in `Game/src/sc_duke.c`), but a tile the game picks that neither has is drawn as nothing ("ran out of 0008"): two unnamed ones, 13 times in DEMO2.
- **No music:** the game's MIDI is not played.
- **No sound effects on an ST** unless `+sound`: its mixer is C, too
  slow for an STE or a Mega STE to play the game with ("Sound").
- **Memory on a TT or a Falcon:** the program takes 2.9 MB (its code,
  data and the game's arrays), and STDL's screen up to 0.5 MB of ST-RAM;
  the rest is the art cache. A TT with 2 MB of ST-RAM and 4 MB of TT-RAM
  has a 1.3 MB cache, in ST-RAM, as the program fills the TT-RAM; with
  16 MB of TT-RAM, 6.8 MB. A TT with no TT-RAM needs more than 4 MB of
  ST-RAM: with 8 MB its cache is 4.1 MB. In Hatari, a Falcon with 4 MB
  has too little left after EmuTOS and its desktop's screen, and the
  program says there is not enough memory for the art cache, as it does
  on a TT with 4 MB and no TT-RAM; one with 14 MB has 6.8 MB.
- **What the game prints once its screen is up** (a level's name, the
  accelerator's lines, a timedemo's end) is not shown: STDL drops it
  until the screen goes (`STDL_UseConsole`, STDL v1.41.0). TOS drew it
  into the first of the screen's three pages, where nothing drew over
  it: on a TT, in Hatari, a timedemo's lines were in the band above the
  picture in 179 of its 370 frames. Hatari's `--conout 2` still has
  every line, the bench tools wait for them there, and an error is
  printed after the screen has gone, on the desktop.
- **The ST build** shows the screen in 16 colours: with the accelerator,
  the Atari's choice; without it, the choice of STDL's experimental
  68000 add-on. Without the accelerator its chunky frames (`+dump`) show
  stray magenta where the TT's don't; not looked into.
