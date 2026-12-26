# Atom Player: design

Approved by the user on 2026-12-20 (approach, look and downloads), with one added priority: **the arrow keys must skip exactly 10 seconds**.

**This is version 1.0.0.** Functions, keys, security, updates and speed still hold. The look, the window layout and the way the picture gets into the
window are replaced by [the design of 2.0](2026-12-25-version-2-look-design.md).

## Why
The user likes VLC's dark macOS skin but is on Windows. They want a VLC-class player that feels like that skin: light, very responsive, slick and professional, with an installer in the same visual language. References: `docs/reference/*.jpg`.

## Must have
1. **Arrow keys (top priority).** Left/Right move exactly 10 s back/forward. They work in full screen, while paused, and with any Atom Player panel focused. Quick taps add up (3 taps = 30 s) without waiting for a jump to finish. A skip stops at the start or the end; it never moves to the next file by itself. With an A-B repeat active it stays inside the section. Up/Down change the volume by 5 (in a focused playlist they move the selection instead).
2. **Formats.** Nearly every known video and audio format, hardware decoded where possible, any resolution.
3. **Subtitles.** Load from a dialog or by dropping files; same-name files load automatically; choose track, timing and size.
4. **Video effects.** Rotate 90/180/270, mirror both ways, crop, brightness, contrast, saturation, gamma, hue, aspect ratio.
5. **Audio boost** to 200 %, with a limiter, plus a 10-band equalizer with preamp and presets.
6. **Playlist.** Files and folders, drop, reorder, remove. Plays in sequence. Never written to disk; gone when the program closes. Files opened from Explorer while Atom Player runs join the same window and start playing.
7. **Repeat** off / one file / whole playlist.
8. **A-B repeat.** One button (and key B): sets A, then B, then clears. Both points show on the timeline and can be dragged. Only that section repeats.
9. **UI** like VLC on macOS, in dark grey and black. The user sent `docs/reference/vlc-mac-library-layout.png` and said they like this layout; build that layout in the dark palette of the other references. See "Window layout".
10. **Engine updates** (added by the user on 2026-12-20): new mpv versions reach players by themselves, inside signed Atom Player releases. See "Updates".
11. **App updates from GitHub** (added by the user on 2026-12-20): Atom Player updates itself whenever the user publishes a signed version at https://github.com/Dark4pooria/Atom-player. See "Updates".
12. **Installer**: one file, same UI language, with an uninstaller.
13. **Secure** (added by the user on 2026-12-20): malware must not be able to use the player to get in. See "Security".

## Light and responsive: hard targets (on this PC)
- Cold window on screen under 250 ms; UI thread never blocks on the engine (no synchronous mpv calls after start-up).
- Key press to timeline/OSD feedback within one frame. Picture after a 10 s skip: under 350 ms on 1080p; on heavy 4K a nearby picture appears under 150 ms, then the exact one.
- Idle or paused: 0 % CPU (no timers redrawing, no polling). Playing 1080p: under 2 % total CPU. 4K60 HEVC 10-bit: no dropped frames.
- Installer under 45 MB.

## Non-goals
Streaming sites, network URLs, media library database, local network and internet sections of VLC's sidebar, disc menus, conversion, shuffle, themes, languages other than English, telemetry.

## Anti-goals
Anything that looks like a web app or default Windows controls. Using VLC's name or cone. Saving the playlist.

## Approaches considered
- **Native C++ with libmpv (chosen).** Win32, Direct2D and DirectComposition UI. GPU rotation/crop, built-in exact A-B loop, smallest footprint.
- Native C++ with libVLC 3: no download, but rotation restarts the video on the CPU and A-B must be emulated.
- C#/WPF or Electron UI: faster to write, heavier, slower to start, needs a runtime.

## Engine facts measured on this PC (do not re-derive)
- libmpv v0.42.0-289 LGPL build in `third_party/mpv`, client API 2.7, `vo=gpu-next`, `gpu-api=d3d11`, `hwdec=auto-safe` gives `d3d11va`.
- `keep-open=always` + `keep-open-pause=no`: at the end `eof-reached` becomes yes, `pause` stays no, the last frame stays; seeking back resumes by itself.
- Exact seek: 70-280 ms on 1080p, about 1.1 s on 4K60 HEVC with 10 s keyframe spacing. Keyframe seek: 25-70 ms.
- A keyframe seek cancels a running exact one within a few milliseconds; another exact one would wait for it. So a tap that comes while the last jump is still on its way shows the nearest key frame at once and the exact frame after that. The engine answers in the order reply, `SEEK`, `PLAYBACK_RESTART`; a restart that comes before the `SEEK` of the newest jump belongs to an older one and does not count.
- What an exact seek costs depends on how far the target is from a key frame, so one fast jump says nothing about the next. Pictures of more than 2.5 million pixels therefore always get the near picture first; smaller ones once an exact seek took more than 300 ms.
- A program that decodes video at the same time (a converter, for example) takes its share of the graphics card's decoder: exact pictures then take two to three times as long (1080p 500-780 ms). Near pictures still came within 140 ms.
- MPEG transport and program streams (`.ts`, `.m2ts`, `.mpg`, `.vob`) do not list their key frames: an exact seek lands on the first one after its target, up to 10 s too late. `hr-seek-demuxer-offset` makes it start earlier. The player uses 3 s for these files (65 ms more on 1080p), checks where the picture landed, and goes to 12 s for the rest of the file if that was wrong. All other containers tested are exact without it.
- The VC-2/Dirac decoder delivers no pictures after a jump back. Not solved; the format is hardly used outside studios.
- `video-rotate`, `video-crop`, `brightness`… and `ab-loop-a/b` change live. `vf=hflip` fails with d3d11 frames: mirror with a `glsl-shaders` MAIN hook sampling `1.0 - HOOKED_pos.x` (or `.y`). The hook runs before rotation, so swap axes when rotated 90/270.
- `af=@atom:lavfi=[equalizer@b0=…,alimiter@lim=level_in=2:limit=0.95:level=0]` works and `af-command atom g 6 equalizer@b0` / `af-command atom level_in 3 alimiter@lim` change it live.

## Decisions made by the builder
- Name **Atom Player** (chosen by the user). Executable `AtomPlayer.exe`, code namespace `atom`, registry names `AtomPlayer`. Icon: original, dark rounded square, three thin light-grey electron orbits around a white play triangle as the nucleus.
- Rotation, mirror, crop, aspect, A-B, subtitle timing and speed reset for each new file; picture adjustments, equalizer, volume and repeat mode last for the session. Saved between runs: volume (capped at 100 % on start), window size and position, equalizer. Nothing about opened files.
- At the natural end of the last file with repeat off, playback stops and the window shows the start screen; Play starts the playlist again from the top.
- A skip that hits the end holds the last frame. Left goes back 10 s and carries on playing; Space or Next continues to the next file.
- Bare streams of pictures (`.h264`, `.hevc`, `.266`, `.mjpeg`) have no times, so nothing can jump in them. The player says once "This file cannot be skipped in", the timeline takes no clicks, and the end leads to the next file as usual.
- A file that cannot be played is marked in the playlist and skipped; if none can be played, playback stops (no endless loop).
- Per-user install (no administrator prompt) to `%LOCALAPPDATA%\Programs\Atom Player`, changeable. Registers Atom Player in "Open with" and Default apps; Windows only lets the user pick the default.
- The interface is drawn by Direct2D on the software device (WARP) first, hardware second: first window about 60 ms instead of 210 ms and no graphics driver in the UI's way; repaints are small and rare. Video is always drawn by the graphics card.
- The installer is unsigned, so Windows shows an unknown-publisher warning. Told to the user.

## Window layout
Top to bottom, values in DIPs; colours in `src/ui/theme.h`.
- **Title bar** (28): gradient; red/yellow/green buttons at left with x, minus and plus glyphs on hover (close, minimise, maximise/restore); centred title = file name, or "Atom Player". Grey buttons when the window is inactive.
- **Menu bar** (24): File, Playback, Audio, Video, Subtitles, View, Help. Dark custom menus. Shown in the library view; hidden in the video view unless Alt is pressed. Right-click on the video opens the same menus as one context menu.
- **Library view** (shown at start, and whenever the list button in the control bar is on):
  - Sidebar (220): LIBRARY: Playlist with a count pill. MY COMPUTER: Videos, Music, Downloads. Headings small caps grey, selected row filled grey with white text. When a video is playing, its picture shrinks into a small preview at the bottom of the sidebar; clicking it returns to the video view.
  - Header strip (24) over the main area: section name at left, search field at right (filters the list as you type).
  - Main area: for an empty playlist the dashed rounded square with a down arrow, "Drop media here", and an "Open media…" button. Otherwise the list: Name, Duration; a play mark on the current row; alternating rows; multi-select; drag to reorder; Delete removes; double-click or Enter plays. Folder sections list the media files in that Windows folder (read on a worker thread, subfolders as rows you can enter); double-click adds to the playlist and plays.
- **Video view**: the picture fills everything between title bar and control bar.
- **Control bar** (36): [previous | play/pause | next] [stop] [list | repeat | A-B], elapsed time, timeline, remaining time, speaker, volume slider 0-200 % with a notch at 100 %, percentage when above 100 %, [effects | full screen]. Previous restarts the file if more than 3 s in, else goes to the previous item. The repeat button shows off, "1" or all. The A-B button shows "A-B", "A-" when only A is set, and is lit while active. Narrow windows drop, in order: volume text, effects, elapsed time.
- **Full screen**: only the picture. Mouse movement shows a floating rounded control bar, centred near the bottom, that fades out after 2.5 s without movement; the pointer hides with it.
- **Panels**: Video effects (tabs Picture, Rotate and crop, Subtitles) and Audio effects (boost and equalizer), floating, dark, with a round x at top left.
- Minimum window size 480 x 320. Default 960 x 620. Opening a video does not resize the window.

## Keyboard
Left/Right -10/+10 s; Ctrl+Left/Right -60/+60 s; Up/Down volume; Space play/pause; F or F11 or Alt+Enter full screen; Esc leaves full screen or closes a panel; M mute; N/P next/previous; S stop; R repeat mode; B A-B; L library view; V next subtitle track; G/H subtitle timing -/+ 50 ms; [ and ] speed; . and , frame step; Ctrl+O open files; Ctrl+Shift+O open folder; Ctrl+U add subtitle; Ctrl+E video effects; Ctrl+Shift+E audio effects; Ctrl+R rotate right; Ctrl+F search; media keys. Left/Right always skip, even while the search field, a slider or a list has focus.

## Security (firm requirement, added by the user on 2026-12-20)
Two ways in matter for a player like this: a booby-trapped media file, and the update channel. Third: malware using the player as a disguise (a fake DLL beside a trusted program, as was done with other players).
- **Only local files, no network from playback.** The engine always runs with `access-references=no` and `demuxer-lavf-o=protocol_whitelist=[file]`. Measured: without them a local `.m3u`, `.pls`, `.url`, `.m3u8`, or an `.m3u` renamed to `.mp4`, makes the engine contact the server it names, and an `.sdp` opens a network port; with them none of 11 trap files did and normal files still play. If either option cannot be set, the engine does not start. Paths with `://` and device paths (`\\.\`, `\\?\GLOBALROOT`) are refused. Media files can never add entries to the playlist: before the engine opens anything it waits for the player (`load_gate`), which stops whatever it did not ask for.
- **Only media formats.** FFmpeg gets a list of allowed formats that leaves out those that only name other files, devices or addresses (`kRefusedFormats` in `engine_options.cpp`).
- **Nothing scriptable.** No config files, scripts, yt-dlp, IPC server, built-in consoles, automatic cover art or audio files.
- **Absurd files cannot take the PC down.** Windows gives the player half of the installed memory, at least 3500 and at most 6000 MB (a job object, `memory-cap` in the log). 8K 10-bit film needs 1.8 GB with the graphics card, 3.1 to 4.8 GB without. At the limit the engine drops pictures or the player ends at once, without an error window; at most the settings of the last 3 s are lost. Only the player itself is limited, not the setup it starts. Closing the window ends the program within 2 s, also while the engine hangs.
- **Pictures** of more than 70 million pixels are refused: 8192 x 8192 plays, 16000 x 16000 would take 10 GB.
- **Every file is opened twice**: first its picture alone with the software decoder, which takes a few milliseconds, then for playing with the graphics card allowed. A file whose picture fails the first time plays without the graphics card. Otherwise some damaged files make the engine try the two decoders for ever.
- **Subtitle files are checked first**, on a worker thread. The engine does not look for any itself: the player finds those with the name of the film, also in `Subs` and `Subtitles`. Refused: text over 100 MB, 1,500,000 lines, a line of 256 KB or 5,000 cues at the same moment; picture subtitles over 500 MB. The heaviest realistic ones stay below (karaoke for a long film: 73 MB, 330,000 lines). A chosen file that is refused gives a message, a found one is left out. Subtitles inside a film are not checked; the memory limit ends those.
- **Only our engine.** The SHA-256 of `engine\libmpv-2.dll` is compiled into `AtomPlayer.exe`. The file is opened without write sharing, hashed on the worker thread and loaded while still open. A changed file is refused: "The video engine file was changed or is damaged. Please reinstall Atom Player."
- **No DLL planting.** All programs link with `/DEPENDENTLOADFLAG:0x800` and call `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)` first thing, so a `version.dll` beside the setup in Downloads is never loaded.
- **Exploit protection.** ASLR with high entropy, DEP, Control Flow Guard, CET shadow stack, stop on heap corruption; at start: no extension-point DLLs, no DLLs from network shares or low-integrity files. libmpv itself has ASLR and DEP but no CFG.
- **No command-line door.** `AtomPlayer.exe` has no switch that loads a DLL, runs a program or unpacks an archive. The only process starts in the whole product: the verified setup (player, on exit), the installed player (setup), a private copy of the uninstaller in a fresh folder under %TEMP% when it lies on another drive (`startPrivateCopy`), and the two fixed addresses in the Help menu (project page, Windows default-apps settings).
- **Files from other programs** (second start, drag and drop) are treated as untrusted text: size limit, path rules above.
- **Install folder:** only the user, SYSTEM and Administrators may write. Extraction and uninstall never follow junctions or links.
- **Updates** are accepted only with the user's own signature, see below.
- **Known limit, told to the user:** decoding runs inside the player's own process, not in a sandbox. A still unknown hole in FFmpeg or mpv could run code with the user's rights. Answer: the protections above and quick engine updates.

## Updates (signed; chosen by the user on 2026-12-20: "Only updates I sign")
- The player accepts an update only if it is signed with the user's private key. The public key is compiled in (`src/core/update_keys.h`, a list so that keys can be replaced later). GitHub is only the delivery van: a hacked account cannot push anything to players.
- **The mpv engine is updated inside Atom Player releases**, never downloaded by players directly. The user's publish command can fetch and test a newer engine.
- Source: `https://api.github.com/repos/Dark4pooria/Atom-player/releases/latest` (public, no token). 404 means no release yet: up to date.
- A release counts when its tag is `v<major>.<minor>.<patch>`, higher than the running version, not a draft or pre-release, and has the assets `AtomPlayer-Setup-<version>.exe` and `AtomPlayer-<version>.update`.
- **`.update` file** (ASCII, LF, at most 4 KB):
  ```
  atom-player-update 1
  version=1.0.1
  file=AtomPlayer-Setup-1.0.1.exe
  size=41234567
  sha256=<64 lowercase hex>
  signature=<base64 of r||s, 64 bytes>
  ```
  ECDSA P-256 with SHA-256 over every byte before `signature=`. The signature is checked before anything else in the file is read. Version, file name and size must match the release, so an old signed setup cannot be passed off as a new one.
- **When:** at most one check a day, at least 20 s after start, not on battery; "Check for updates" in Help checks now. "Update Atom Player automatically" is on by default.
- **Transport:** HTTPS only, hosts `api.github.com`, `github.com`, `*.githubusercontent.com`, checked at every redirect; size limits; User-Agent `AtomPlayer`; nothing about the user is sent.
- **Install:** stored in `%LOCALAPPDATA%\Atom Player\updates`. Right before launch the signature, size and SHA-256 are checked again on the file while it is held open without write sharing. A small "Update ready" button appears at the right of the title bar; clicking it restarts into the new version. Otherwise it installs silently when the player closes: `/S /UPDATE` (plus `/RELAUNCH` after a click). Playback is never interrupted. Never downgrade. A setup that fails twice is not tried again by itself.
- With the automatic option off, the button says "Update available" and downloads only after a click.

## Publishing
- The private key lives outside the project in `%USERPROFILE%\Atom Player signing key`, encrypted for this Windows account (DPAPI). It is never in the repo, on GitHub or in a build. `scripts/signing-key.ps1 -Backup <file>` writes a password-protected copy that works on another PC. Without key and backup, installed players cannot be updated any more.
- `scripts/publish.ps1` does it all: optional newer engine (at least 7 days old, SHA-256 and GitHub build attestation checked, player tests run), new version number, build, tests, signature, GitHub release. It stops before the signature if this PC cannot run every test.
- The same source gives the same bytes. `scripts/package.ps1` builds everything that gets installed twice, in two folders, and stops unless both results are equal: a mistake of the processor or the memory never reaches players.
- No release automation on GitHub: it would need the key there.
- The repo must build from a fresh clone: the engine archive (28 MB, under GitHub's 100 MB limit) is committed in `third_party`, the unpacked 99 MB DLL is not. `tools/` (FFmpeg), `build/`, `dist/` and `third_party/mpv` are git-ignored; tests that need FFmpeg are skipped without it.

## Command line
`AtomPlayer.exe [files or folders…] [--new-window] [--log=<file>] [--update-feed=<url>] [--data-dir=<folder>]` (the last two are for tests; the feed must be a `http://127.0.0.1` address and is refused otherwise).
`--log` writes one line per event: `<ms since process start> <tag> key=value …` with tags `memory-cap`, `window-shown`, `first-paint`, `engine-ready`, `load`, `loaded`, `failed`, `engine-failed`, `key`, `skip`, `seek`, `restart`, `position` (once per second), `end`, `play-index`, `playlist`, `volume`, `repeat`, `loop`, `rotate`, `mirror`, `crop`, `subtitle`, `fullscreen`, `view`, `update`, `exit`. File paths are logged as file names only.
