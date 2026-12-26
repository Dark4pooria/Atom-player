# Atom Player 2.0: the new look

The owner approved a mockup on 25 December 2026 ("use this look as version 2.0"): Atom Player in the design language of Dusk, their
download manager. The mockup is `notes/mockup-2.0.html` (not published). Only the look changes. Every function, key, security rule and
test of 1.0.0 stays, and the 10-second arrow keys stay the most important feature.

## Goals

- The program and its installer look like the mockup, at every scaling from 100 to 300 %.
- As light and as fast as 1.0.0: the same start-up, arrow-key and playback measurements as in `docs/performance.md`.
- 1.0.0 updates to 2.0.0 and keeps its settings.

Not wanted: new functions, a light theme, animations for show, a web view or another toolkit.

## Colours and shapes

| What | Value |
|---|---|
| Window | `#19191b`, with soft glows behind the sidebar: red-brown `#7a514b` top left, blue `#43577c` at two thirds of the height on the left, brown `#40362f` beside it |
| Sidebar | glass: white 8 % at the top to 2 %, 1 px edge of white 12 %, corners 11 |
| Sheet (list side) | `#1e1f21`, corners 11; header fades from `#2a2b2c`, footer to `#292a2b`; hairlines `#e4e7ee` 8 to 10 % |
| Text | `#f1f2f6`, second `#cfd1d8`, third `#b7b9c0`; in the sidebar `#fbeee9`, its icons `#e6d3cb`, its captions `#dcc9c1` |
| Active, main button | solid `#1570ee` with white text, a light upper edge (white 28 %) and a blue shadow. Never white text on the lighter accent |
| Accent on dark | `#4a95ff` for bars, `#9cc6ff` for text and icons that are on |
| Selected or playing row | `#1874f4` at 30 %, edge `#5fa3ff` at 60 %, corners 9 |
| A-B section | `#ffd25c` |
| Errors, music | `#ff9d98`, `#ff8f8a` |
| Close button under the mouse | `#fe4c46` at 90 % |
| Tracks | `#e4e7ee` at 15 to 18 %, 4 high, white round knob 12 |
| Floating glass | what lies behind, blurred (about 18), under `#26272b` at 52 to 55 %, edge white 12 %, corners 12, large soft shadow |
| Type | Inter 400, 500, 600 (SIL Open Font License, built into the program, never installed); Segoe UI for scripts Inter lacks |
| Icons | own line icons, 2 px as in the mockup, round ends, on a 24 grid; the skip buttons carry a small "10" |

## The playlist window

Left, on glass: the program's icon and name; Playlist (blue, with the number of files in a white pill) ; My computer with Videos, Music and
Downloads; at the bottom a small card with the running video and its name, a click opens the video view.

Right, on the sheet: a toolbar with Open (blue), open folder, add subtitles and the menu button, then search with its key "Ctrl F", then the
Windows buttons (minimise, maximise with Snap Layouts, close) in place of the coloured dots. Below it the title with the number of files and
their total length, and the switch Repeat Off / One / All. Rows have an icon (blue for video, red for music), the name and the length; the
playing row is blue and shows its position and a progress bar. At the bottom the controls: back 10, play or pause (round, blue), forward 10,
stop, time, position bar, time left, volume, effects, full screen. Next and previous file, playlist or video, A-B and the rest keep a place.

The menus File to Help open from the menu button, and with Alt and F10 as before.

## The video view

The video fills the whole window. A glass title bar (icon, name, playlist button, Windows buttons) and a glass control bar float over it, in
the window as in full screen. Both leave when the mouse rests over a playing video and come back when it moves; they stay while paused.
The position bar shows the A-B section in yellow. A tap on an arrow key shows a small glass sign "+10 s"; quick taps add up ("+30 s").
Sound, video and subtitle panels and all menus are glass too.

## How the glass is made

The engine can draw into a swap chain that the program shows itself (`d3d11-output-mode=composition`, `d3d11-composition-size`,
`display-swapchain`). Then video, blur and controls lie in one composition tree of one window, and Windows blurs on the graphics card.
This was tried first in a throwaway program, cost neither smoothness nor arrow-key speed, and is what was built. Where it cannot work, and on
a screen in HDR mode, the engine keeps a window of its own. The same controls then lie above it, at the same places, on solid glass.

- No glass is in the tree while the controls are away: playback then costs what it costs in 1.0.0.
- Solid `#26272b` in place of the blur when Windows' transparency effects are off, in energy saver, in high contrast, in a remote session,
  on a screen in HDR mode, or when the blur cannot be made.

## Security

Everything in "Security" of the design of 1.0.0 stays: the hash check of the engine, the closed lists of file kinds and options, the gate
for files that want to open something else. New are only these:

- **No new DLL.** The composition tree comes from Windows' own `dcomp.dll`, `d3d11.dll` and `dxgi.dll`, taken from System32 only.
- **The engine's picture is never followed by an address that may be old.** The engine tells the address of its swap chain once, while it
  starts and has nothing to do yet; the program takes its own reference then. Later addresses are only compared. If the output is lost, a
  second engine with the same options and the same hash check goes on in a window of its own.
- **`ATOM_TEST`**, a variable of the environment, knows three words: `bare` (no bars and signs), `solid` (no blur), `engine-window` (the
  engine's own window). Each only chooses between ways that are built in and that Windows or the graphics card can choose as well. It takes no
  path, no address, no option of the engine and no number; every other word means nothing. Whoever can set it for the program gains nothing.
- **`ATOM_AO`**, which 1.0.0 passed on to the engine as it was, knows two words now: `null` (silent) and `pcm` (the sound goes into a file, for
  the test that listens to every format). `pcm` counts only in a program that was started with `--log`: the environment alone cannot make the
  player write anything about opened files to disk.
- **The display stays on** while something plays, with the ordinary request of every video player (`SetThreadExecutionState`), taken back on pause,
  at the end, on stop and when the program ends; Windows drops it by itself if the program dies. 1.0.0 did the same through the engine.

## The installer

The same window, glows, glass card, Inter, blue button and blue progress bar. Steps, texts and behaviour stay.

## Done when

- All test programs and end-to-end tests of 1.0.0 pass, with checks changed only where the look itself changed, plus new ones for the glass,
  the "+10 s" sign, the menu button, the repeat switch and the fallbacks.
- Pictures of the real windows at 100, 150 and 200 % lie beside the mockup and agree with it.
- Measured against 1.0.0 on the same PC: start, arrow keys, 4K playback with and without the controls.
- `dist\AtomPlayer-Setup-2.0.0.exe` is packed. Nothing is pushed or published without the owner's yes.
