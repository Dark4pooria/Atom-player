# Atom Player Implementation Plan

> **For agentic workers:** build task by task. The headers in `src/**.h` are the interfaces and already compile; implement them, do not redesign them.

**Goal:** A light, native Windows video player that looks like VLC on macOS in dark grey and black, with exact 10-second arrow-key skips, a matching installer, and signed automatic updates.

**Architecture:** Static libraries `atom_core` (pure logic), `atom_engine` (libmpv wrapper, engine store, updater) and `atom_ui` (Direct2D/DirectComposition toolkit); `AtomPlayer.exe` on top; a separate installer that reuses `atom_ui`. The video is a child window owned by libmpv (`wid`); all other pixels are ours, repainted only on change.

**Tech Stack:** C++20, MSVC 14.44, Windows SDK 26100, CMake + Ninja, libmpv 0.42-dev (LGPL), no other libraries.

**Spec:** `docs/superpowers/specs/2026-12-20-atom-player-design.md`

## Global constraints
- Windows 10 1809+ x64. Static C runtime. `/W4` clean. No third-party code besides libmpv.
- UI thread never calls a synchronous mpv function after start-up. Nothing polls; nothing repaints without a change.
- Colours and sizes from `src/ui/theme.h`. Sentence case in all text, except panel titles ("Video Effects", "Audio Effects"). No VLC name or cone.
- Nothing about opened files is written to disk, except `--log` (file names only).
- Security: the design section "Security" is binding for every task. No new command-line switch, process start, DLL load or network access without it being named there.
- Tests never make sound (`ATOM_AO=null` makes `Player` use mpv's null audio output), never touch the user's real settings (`--data-dir`), never download anything, and only stop processes they started.

## Review focus
1. Arrow keys hammered or held during loading, at the end, in an A-B loop, or with the search field focused: exact target, no freeze, no jump to another file.
2. Broken, missing, zero-length or locked files in the playlist, alone or with repeat all: marked, skipped, never an endless loop.
3. Paths with spaces, non-ASCII names, `#`, `%`, very long paths, network and removable drives.
4. Monitor changes: mixed DPI, a window moved between monitors, full screen on the second monitor, device loss.
5. Update interrupted half-way (no network, full disk, process killed, wrong hash): the player still starts with a working engine.

## Tasks
| # | Task | Files | Proof |
|---|---|---|---|
| 1 | Core logic | `src/core/*.cpp`, `tests/core_tests.cpp`, `tests/tests.cmake`, `tests/check.h` | `core_tests` passes |
| 2 | Engine wrapper | `src/engine/engine_file.*`, `src/engine/mpv_api.*`, `src/engine/player.cpp`, `tests/player_tests.cpp` | `player_tests` against real clips |
| 3 | Signed updates | `src/core/release_feed.cpp`, `src/core/update_manifest.cpp`, `src/engine/updater.cpp`, `tests/updater_tests.cpp`, `tests/feed_server.py` | `core_tests`, `updater_tests` against a local feed |
| 4 | UI toolkit | `src/ui/*.cpp`, `tests/ui_gallery.cpp` | gallery screenshots next to the references |
| 5 | Installer logic, icon, resources | `src/setup/payload.cpp`, `install_steps.cpp`, `packer.cpp`, `setup.cmake`, `assets/*`, `src/app/app.rc`, `src/app/app.manifest`, `tests/setup_tests.cpp` | round trip, install and uninstall in a scratch folder |
| 6 | Test clips and end-to-end harness | `tests/make_media.py`, `tests/e2e/*.py` | clips decode; harness drives any build by log and screenshots |
| 7 | App controller and commands | `src/app/app.cpp`, `src/app/commands.cpp`, `tests/app_tests.cpp` | `app_tests`: skips, playlist, loop, failures with the real engine |
| 8 | Main window, control bar, HUD, start-up | `src/app/main.cpp`, `main_window.cpp`, `control_bar.cpp`, `hud.*`, `video_host.*` | running player |
| 9 | Library view and effects panels | `src/app/library_view.cpp`, `effects_panels.cpp` | screenshots |
| 10 | Installer window | `src/setup/setup_main.cpp`, `setup_window.*` | screenshots, silent and normal runs |
| 11 | Integration, formats, performance | everything | e2e suite, format matrix, measured targets from the spec |
| 12 | Packaging and publishing | `scripts/package.ps1`, `scripts/sign-update.ps1`, `scripts/publish.ps1`, `README.md`, `THIRD-PARTY-NOTICES.txt` | installer built, update from 1.0.0 to a test 1.0.1 works |
| 13 | Independent review, security review with attack tests, fixes | | no confirmed defects left |

Tasks 1-7 run first (1 before 2, 3 and 7; 2 and 3 before 7). Then 8-10 in parallel, then 11-13.

### Tests that must exist (names and values)
- `seek`: one tap at 42.5 -> exact 52.5; three taps 100 ms apart from 42.5 -> final exact command 72.5 and display 72.5 right after the third tap; tap left at 4 -> 0 with `hitStart`; tap right at 115 of 120 -> 119.96 with `hitEnd`; loop 20-30 at 25, right -> 29.96, left -> 20; after an exact seek that took 900 ms the next tap previews first, then goes exact; a target survives position reports that arrive before the restart; held key (33 ms repeats for 2 s) sends previews only while held and ends exact at start + 10 x taps.
- `playlist`: the rules in `playlist.h` including all-failed with repeat all -> nullopt, removing the current item, moving around the current item.
- `ab_loop`: press at 10, 20 -> active 10-20; press at 20, 10 -> 10-20; second press 0.1 s later refused; drag limits.
- `audio_chain`: 100 % and no equalizer -> no chain; 200 % -> gain 8.0; locale-independent numbers; updates touch only changed bands.
- `release_feed`: newer version with both assets -> found; equal or older, draft, pre-release, missing `.update`, wrong asset name, wrong host, http, garbage JSON -> nullopt.
- `update_manifest`: genuine file accepted; any single changed byte, other key, missing or second signature, extra line, CRLF, reordered fields, 5 KB file, version not matching the file name -> nullopt.
