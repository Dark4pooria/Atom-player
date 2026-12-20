# Atom Player

A light, fast video player for Windows 10 and 11 in dark grey and black, inspired by the look of VLC on the Mac.

- Plays nearly every video and audio format, with hardware decoding
- **Left and Right arrow keys jump exactly 10 seconds**; quick taps add up
- Playlist with drag and drop, repeat one or all, A-B repeat. Nothing about your files is ever saved
- Subtitles: load, choose, shift in time, resize
- Rotate, mirror, crop, brightness, contrast, colour
- Sound boost up to 200 % with a limiter, 10-band equalizer
- Updates itself, and only with signed updates

## Install

Download `AtomPlayer-Setup-<version>.exe` from [Releases](https://github.com/Dark4pooria/atomplayer/releases/latest) and run it.
No administrator rights needed. Windows may show an "unknown publisher" warning, because the installer has no paid certificate.

## Keys

| Key | Action |
|---|---|
| Left / Right | Back / forward 10 seconds |
| Ctrl + Left / Right | Back / forward 1 minute |
| Up / Down | Volume |
| Space | Play or pause |
| F, F11 or double click | Full screen |
| B | Set A, set B, clear the A-B repeat |
| R | Repeat off, one, all |
| N / P | Next / previous file |
| M | Mute |
| V, G / H | Next subtitle track, subtitle timing |
| [ / ] | Slower / faster |
| . / , | One frame forward / back |
| Ctrl + R | Rotate right |
| Ctrl + E, Ctrl + Shift + E | Video effects, audio effects |

## Security

- Media files can never reach the network: playlists, links and references inside files are ignored.
- The player loads only the exact video engine it was built with.
- Updates are accepted only with the publisher's signature (ECDSA P-256). A hacked GitHub account is not enough.
- No telemetry. The only connection is one update check a day to GitHub, which can be turned off in the Help menu.

Found a problem? Please report it privately through the repository's Security tab.

## Build

Needs Visual Studio 2022 Build Tools (C++ and Windows 11 SDK), CMake and Ninja.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Target AtomPlayer
```

The program is then in `build\release`. The video engine is in `third_party` and unpacked automatically.

## Publish a new version (owner only)

```powershell
powershell -ExecutionPolicy Bypass -File scripts\publish.ps1 -Version 1.0.1
```

This builds, tests and signs the installer, then releases it after you confirm. Add `-UpdateEngine` to include a newer mpv engine.
It needs the signing key, which is never in this repository.

## Credits

Plays media with [mpv](https://mpv.io) (libmpv, LGPL) and [FFmpeg](https://ffmpeg.org). See `THIRD-PARTY-NOTICES.txt`.
Not affiliated with VideoLAN, mpv or FFmpeg.
