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
