# Performance

## 2.0 beside 1.0.0

<!-- The first line of numbers and both tables come from: python tests/e2e/measure.py --report <file of the runs> -->

How it is measured: `python tests/e2e/measure.py <exe> <media> --against <AtomPlayer.exe of 1.0.0>` on one quiet PC (i9-14900KF, RTX 4070 Ti,
Windows 11). Both programs run in turn, round by round, each run with fresh settings, so whatever else the PC does meets both alike. A run
in which somebody touched the keyboard is thrown away and done again. The tables show the median of all rounds and the worst single value.

- Times of a skip go from the key to the picture on the screen itself (desktop duplication): every frame of the test films carries its number.
  The time until the position changes is read from the player's own window (PrintWindow); a capture takes about 13 ms for that alone.
- 2.0 is measured as people see it, with its controls over the film. While a film runs, they leave after 2.5 s; "with the controls on show"
  means that the mouse kept moving.
- "31 in a row": when nothing but the film changes on the screen, the driver of the graphics card slows its video decoder down after about
  11 s of skipping, and exact pictures take about 120 ms longer. That needs a paused film without controls and without the sign, which
  only happens with the test switch `ATOM_TEST=bare`. So this state is measured too, but nothing is asked of it.
- The blur of the glass is not the work of the player but of the desktop (`dwm.exe`), which puts all windows together. The load of the
  desktop therefore stands beside that of the player; it contains everything else on the screen as well.
- Lost and late pictures are read off the screen in the same way. A number that never came is lost; a frame that stood longer than 25 ms,
  one and a half of its time, is late.

What is allowed: 5 % or 5 ms more than 1.0.0, whichever is larger; 15 ms more for the exact picture in 4K; 10 ms more until the window is on
the screen; 25 MB more memory; not one lost picture more. The limits that 1.0.0 had to keep stay as they were.

Measured on 26 December 2026. Every limit is kept.

| | 1.0.0 | 2.0 | Allowed | |
|---|---|---|---|---|
| Window on screen | 32 ms, worst 36 | 36 ms, worst 41 | 42 ms | met |
| First picture, 1080p | 423 ms, worst 431 | 429 ms, worst 451 | 444 ms | met |
| First picture, 4K60 HEVC 10-bit | 440 ms, worst 485 | 446 ms, worst 484 | 463 ms | met |
| Key to position, 1080p, paused | 14 ms, worst 15 | 14 ms | 19 ms | met |
| Key to position, 1080p, playing | 15 ms | 15 ms, worst 16 | 20 ms | met |
| Key to position, 4K60, paused | 14 ms, worst 21 | 14 ms, worst 15 | 19 ms | met |
| Key to position, 4K60, playing | 15 ms | 15 ms | 20 ms | met |
| 10 s skip, 1080p, paused, exact picture | 257 ms, worst 270 | 257 ms, worst 271 | 270 ms | met |
| 10 s skip, 1080p, playing, exact picture | 132 ms, worst 236 | 132 ms, worst 236 | 138 ms | met |
| The same, first half of 31 in a row | 255 ms, worst 266 | 257 ms, worst 275 | 268 ms | met |
| The same, second half | 256 ms, worst 273 | 256 ms, worst 274 | 268 ms | met |
| Without controls and sign, first half | 255 ms, worst 266 | 257 ms, worst 273 | - | - |
| Without controls and sign, second half | 256 ms, worst 273 | 255 ms, worst 268 | - | - |
| 10 s skip, 4K60, paused, nearby picture | 27 ms, worst 28 | 27 ms, worst 28 | 32 ms | met |
| 10 s skip, 4K60, playing, nearby picture | 27 ms, worst 42 | 28 ms, worst 34 | 32 ms | met |
| 10 s skip, 4K60, paused, exact picture | 639 ms, worst 655 | 639 ms, worst 653 | 654 ms | met |
| 10 s skip, 4K60, playing, exact picture | 312 ms, worst 583 | 319 ms, worst 584 | 327 ms | met |
| Closing, empty | 261 ms, worst 273 | 86 ms, worst 93 | 274 ms | met |
| Closing, 1080p playing | 124 ms, worst 130 | 118 ms, worst 129 | 130 ms | met |
| Closing, 4K60 playing | 111 ms, worst 118 | 108 ms, worst 115 | 116 ms | met |
| Empty window, one core | 0.03 %, worst 0.04 | 0.04 % | 0.10 % | met |
| 1080p paused, one core | 0.04 % | 0.04 % | 0.20 % | met |
| 4K60 paused, one core | 0.04 % | 0.04 % | 0.20 % | met |
| 1080p playing, whole processor | 0.11 % | 0.10 % | 2.00 % | met |
| The same with the controls on show | 0.11 % | 0.12 % | 2.00 % | met |
| Memory, empty window | 81 MB, worst 82 | 84 MB, worst 85 | 106 MB | met |
| Memory, 1080p playing | 181 MB, worst 184 | 179 MB, worst 180 | 206 MB | met |
| Memory, 1080p with the controls on show | 181 MB, worst 184 | 179 MB, worst 181 | 206 MB | met |
| Memory, 4K60 playing | 365 MB | 351 MB, worst 362 | 390 MB | met |
| Memory, 4K60 with the controls on show | 365 MB | 353 MB, worst 363 | 390 MB | met |
| 4K60, full screen, a minute per round: pictures lost | 0 | 0 | 0 | met |
| Pictures late | 282 | 0 | - | - |
| The same with the controls on show: lost | 1 | 0 | 1 | met |
| Pictures late | 516 | 337 | - | - |

What the programs and the desktop need meanwhile:

| State | Version | CPU of the PC | GPU 3D | GPU decoder | Memory | GPU memory | Wake-ups per second | Threads | Desktop: one core | Desktop: GPU 3D |
|---|---|---|---|---|---|---|---|---|---|---|
| empty | 1.0.0 | 0.00 % | 0.0 % | 0.0 % | 81 MB | 10 MB | 68 | 42 | 1.8 % | 0.0 % |
| empty | 2.0 | 0.00 % | 0.0 % | 0.0 % | 84 MB | 14 MB | 70 | 40 | 1.8 % | 0.0 % |
| 1080p paused | 1.0.0 | 0.00 % | 0.0 % | 0.0 % | 214 MB | 151 MB | 69 | 44 | 2.0 % | 0.2 % |
| 1080p paused | 2.0 | 0.00 % | 0.0 % | 0.0 % | 210 MB | 151 MB | 69 | 44 | 2.3 % | 0.2 % |
| 1080p playing | 1.0.0 | 0.11 % | 0.4 % | 3.2 % | 181 MB | 145 MB | 748 | 53 | 4.3 % | 0.5 % |
| 1080p playing | 2.0 | 0.10 % | 0.2 % | 3.2 % | 179 MB | 145 MB | 636 | 43 | 4.4 % | 0.2 % |
| 1080p playing, controls | 2.0 | 0.12 % | 0.3 % | 3.2 % | 179 MB | 145 MB | 722 | 44 | 5.5 % | 0.5 % |
| 4K60 paused | 1.0.0 | 0.00 % | 0.0 % | 0.0 % | 413 MB | 848 MB | 71 | 50 | 2.0 % | 0.2 % |
| 4K60 paused | 2.0 | 0.00 % | 0.0 % | 0.0 % | 408 MB | 848 MB | 69 | 44 | 2.5 % | 0.2 % |
| 4K60 playing | 1.0.0 | 0.17 % | 2.1 % | 10.0 % | 365 MB | 831 MB | 941 | 51 | 5.4 % | 0.6 % |
| 4K60 playing | 2.0 | 0.16 % | 1.9 % | 10.0 % | 351 MB | 831 MB | 846 | 45 | 5.3 % | 0.2 % |
| 4K60 playing, controls | 2.0 | 0.18 % | 2.0 % | 10.0 % | 353 MB | 831 MB | 961 | 44 | 7.0 % | 0.8 % |
| sound | 1.0.0 | 0.03 % | 0.1 % | 0.0 % | 81 MB | 10 MB | 299 | 44 | 2.5 % | 0.2 % |
| sound | 2.0 | 0.03 % | 0.1 % | 0.0 % | 85 MB | 14 MB | 284 | 39 | 3.0 % | 0.2 % |

Neither version grows with use:

| | Version | Memory | GPU memory | Handles | Threads | GDI + USER objects |
|---|---|---|---|---|---|---|
| 200 file changes | 1.0.0 | 189 to 203 MB | 33 to 36 MB | 555 to 558 | 52 to 52 | 42 to 42 |
| 200 file changes | 2.0 | 182 to 197 MB | 36 to 36 MB | 568 to 570 | 50 to 50 | 31 to 31 |
| 1000 skips | 1.0.0 | 256 to 260 MB | 135 to 135 MB | 565 to 615 | 51 to 47 | 42 to 44 |
| 1000 skips | 2.0 | 253 to 257 MB | 136 to 136 MB | 570 to 620 | 48 to 44 | 32 to 34 |

Not settled: in full screen, while a 1080p film plays, the exact picture after a skip came up to about 0.1 s later in 2.0 than in 1.0.0 in
some runs (for example 202 instead of 146 ms) and equally fast in others. The PC was in use during most of the slow runs. The timeline and
the sign answer the key equally fast in every run, and the skip is exact in both versions.

## 1.0.0

Measured on 20 December 2026 with the real `AtomPlayer.exe` on an i9-14900KF (32 threads) with an RTX 4070 Ti, Windows 11, while
the PC was otherwise quiet (2 to 4 % load), with the `tests/e2e/measure.py` of that time. Medians of three runs; times from the
key or start to the change in the player's own window (captured with PrintWindow). Other work on the PC spoils these numbers, so
compare runs on the same quiet PC only.

| Target in the design | Measured | |
|---|---|---|
| Window on screen under 250 ms | 27 ms | met |
| Key to timeline within one frame | 14 ms (1080p and 4K) | met |
| Picture after a 10 s skip, 1080p, under 350 ms | 264 ms, worst 285 | met |
| 4K: nearby picture under 150 ms, then the exact one | 28 ms, worst 35; exact one 639 ms, worst 667 | met |
| Idle or paused: 0 % CPU | 0.06 % of one core (0.00 % of the PC) | see wake-ups |
| 1080p: under 2 % CPU | 0.12 % of the PC (4 % of one core) | met |
| 4K60 HEVC 10-bit: no dropped frames | 0 of 720 dropped or late (also 8K HEVC: 0 of 360) | met, engine with the player's settings in a test window |
| Installer under 45 MB | not built here; the engine archive is 28.4 MB | open |

First picture after the start: 328 ms for 1080p, 340 ms for 4K60 HEVC 10-bit (each file is opened twice, see the design).

| State | CPU of the PC | GPU 3D | GPU decoder | Memory | GPU memory | Wake-ups per second | Threads |
|---|---|---|---|---|---|---|---|
| Empty window | 0.00 % | 0 % | 0 % | 81 MB | 10 MB | 66 | 42 |
| 1080p paused | 0.00 % | 0 % | 0 % | 165 MB | 128 MB | 66 | 50 |
| 1080p playing | 0.12 % | 0.2 % | 3.2 % | 151 MB | 129 MB | 623 | 50 |
| 4K60 HEVC 10-bit paused | 0.00 % | 0 % | 0 % | 358 MB | 813 MB | 66 | 50 |
| 4K60 HEVC 10-bit playing | 0.21 % | 1.7 % | 10 % | 330 MB | 810 MB | 827 | 50 |
| Sound only (FLAC) | 0.03 % | 0.2 % | 0 % | 81 MB | 10 MB | 225 | 44 |

**Wake-ups while idle or paused**: 65 of the 66 per second are one thread of the NVIDIA driver (`nvwgf2umx.dll`) that belongs to the
engine's Direct3D 11 device; the bare engine without Atom Player's window has the same thread at the same rate. The window itself
draws in software and is silent. The rest is the engine's `curl` thread, once per second, although network access is off.
Neither can be switched off from outside the engine. While playing, the window thread wakes once per position report of the engine
(34 per second at 1080p, 22 with sound only) and repaints only when the shown time or the timeline changes.

**Nothing grows.** 200 file changes: memory 185 to 194 MB, handles 555 to 558, threads 50, window objects 42. 1000 skips: memory
256 to 259 MB, handles 549 to 601, threads 51 to 47, window objects 42 to 44.

**Size on disk**: `AtomPlayer.exe` 1.3 MB, the engine `libmpv-2.dll` 103.6 MB.
