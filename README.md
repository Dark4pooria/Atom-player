# Atom Player

A light, fast video player for 64-bit Windows 10 and 11 in the look of dark glass.

![A video playing in Atom Player](docs/screenshots/player.png)

![The playlist, with the running video in the corner](docs/screenshots/library.png)

- Plays nearly every video and audio format, with hardware decoding
- **Left and Right arrow keys jump exactly 10 seconds**; quick taps add up
- Playlist with drag and drop, repeat one or all, A-B repeat. Atom Player keeps no list of what you played
- Subtitles: load, choose, shift in time, resize
- Rotate, mirror, crop; brightness, contrast, colour
- Sound boost up to 200 % with a limiter, 10-band equalizer
- The film fills the whole window. Title and controls float over it as glass and leave when the mouse rests
- Updates itself, and only with signed updates

## Install

Download `AtomPlayer-Setup-<version>.exe` from [Releases](https://github.com/Dark4pooria/Atom-player/releases/latest) and run it.
If there is no release yet, you can build it yourself; see below.
No administrator rights needed. Windows may show an "unknown publisher" warning, because the installer has no paid certificate.

## Keys

| Key | Action |
|---|---|
| Left / Right | Back / forward 10 seconds |
| Ctrl + Left / Right | Back / forward 1 minute |
| Up / Down | Volume; in the playlist view, choose a file |
| Space | Play or pause |
| S | Stop |
| F, F11, Alt + Enter or double click | Full screen |
| Esc | Leave full screen, close a panel |
| L | Playlist view or video |
| B | Set A, set B, clear the A-B repeat |
| R | Repeat off, one, all |
| N / P | Next / previous file |
| M | Mute |
| V | Next subtitle track |
| G / H | Subtitles earlier / later |
| [ / ] | Slower / faster |
| . / , | One frame forward / back |
| Ctrl + R | Rotate right |
| Ctrl + E, Ctrl + Shift + E | Video effects, audio effects |
| Ctrl + O, Ctrl + Shift + O | Open files, open a folder |
| Ctrl + U | Add a subtitle file |
| Ctrl + F | Search |
| Alt or F10 | Menus. The menu button and a right click on the film open the same ones |

The play, stop, next and previous keys of a keyboard or headset work too.

## Glass

The bars show the film behind them, blurred. If you prefer plain dark bars, switch off "Transparency effects" in the settings of Windows:
Personalisation, Colours. The player also does without the blur while Windows saves energy, in a high contrast theme, over a remote connection, on a
screen in HDR mode, and on PCs whose graphics card cannot do it. All controls stay the same.

## Security

- Media files can never reach the network: playlists, links and references inside files are ignored.
- The player loads only the exact video engine it was built with.
- Updates are accepted only with the publisher's signature (ECDSA P-256). A hacked GitHub account is not enough.
- No telemetry. By itself the player only contacts GitHub, to look for an update at most once a day and to download it.
  Downloading and installing updates by itself can be turned off in the Help menu; the daily check remains.

Found a problem? Please report it privately through the repository's Security tab.

## Build

Needs Visual Studio 2022 Build Tools (C++ and Windows 11 SDK), CMake and Ninja.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Target AtomPlayer
```

The program is then in `build\release`. The video engine is in `third_party` and unpacked automatically.

## Publish a new version (owner only)

```powershell
powershell -ExecutionPolicy Bypass -File scripts\publish.ps1 -Version 2.0.1
```

This builds, tests and signs the installer. After you confirm, it puts the source and the release on GitHub. Add `-UpdateEngine` to include a newer mpv engine.
It needs the signing key, which is never in this repository, and for the tests Python and FFmpeg: `ffmpeg.exe` and `ffprobe.exe` in
`tools\ffmpeg\bin`. The first time it also makes the test clips in `build\media` (3 GB, or 7 GB on an exFAT drive), which takes about five minutes.

## Licence

Atom Player is under the [MIT licence](LICENSE). The video engine in `third_party` and in the installer belongs to others and keeps
its own licences. The typeface Inter, which is built into the program, is under the SIL Open Font License 1.1. For both see
[THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).

## Credits

Plays media with [mpv](https://mpv.io) (libmpv, LGPL) and [FFmpeg](https://ffmpeg.org), writes in [Inter](https://rsms.me/inter) by
The Inter Project Authors. See `THIRD-PARTY-NOTICES.txt`.
Not affiliated with VideoLAN, mpv or FFmpeg.
