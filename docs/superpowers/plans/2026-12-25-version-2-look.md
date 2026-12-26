# Atom Player 2.0 Look: Implementation Plan

> **For agentic workers:** build task by task. This plan fixes decisions, names, signatures, values and tests; how a function works inside is
> yours. Read first: the design, `build/map/interface-map.md` (what 1.0.0 does and which tests hold which place) and your own task.

**Goal:** Atom Player, its installer and its removal program look like the approved mockup. Every function, key, security rule and speed of
1.0.0 stays. The 10-second arrow keys stay the most important feature.

**Architecture:** The engine draws into a swap chain that our main window shows itself. Picture, blur and controls lie in one DirectComposition
tree of one window. A part of the widget tree can become a **layer**: it has pixels of its own, lies on glass and fades by itself. Menus and panels
stay windows of their own; their glass shows the main window's pixels a second time, blurred. Where this cannot work, the engine gets its child
window back and the glass turns solid; the layout is the same.

**Tech Stack:** as 1.0.0 (C++20, MSVC, Direct2D on WARP, DirectComposition, libmpv). New: the font Inter 4.001 (SIL Open Font License), built in.

**Spec:** `docs/superpowers/specs/2026-12-25-version-2-look-design.md`. **Mockup:** `notes/mockup-2.0.html`; its pictures at 100, 150 and 200 % are
`build/plan/mockup-100.png`, `-150.png`, `-200.png` (playlist window 680x500, video window 680x410).

## Global constraints
- All constraints of `2026-12-20-atom-player.md` hold: Windows 10 1809+ x64, static runtime, `/W4` clean, no new library, no synchronous mpv call on
  the UI thread after start-up, nothing polls, nothing repaints without a change, nothing about opened files on disk, sentence case.
- **Security** of `2026-12-20-atom-player-design.md` is binding. New in 2.0, and nothing else: the variable `ATOM_TEST` (task 3), a request to Windows to
  keep the display on, the messages about energy saver and transparency. No new DLL, process, switch, network or file access.
- `src/core/update_keys.h` is not touched. No signing, publishing, pushing, installing. Pack only.
- No function gets lost: section 17 of the map lists 60 that the mockup does not show. Each task names the numbers it answers for.
- Colours and sizes only from `theme.h` and `glass.h`. No colour literal in another file (the engine's black excepted).
- `build/` and `notes/` are not in Git. Nobody cleans `build/v1`, `build/plan`, `build/map`, `build/media`, `build/hostile`; no test of the suite may need them (measurements and pictures of tasks 1 and 9 may).
- **Tests ask for places, they do not know them.** Every bar and view answers `places()` (task 3); no test writes a number of the look again.
- Every task leaves all programs building. Tasks of one group run at the same time: touch only your own files. If you need a change
  elsewhere, write it into your result. Build in `build/<your name>`. One window test, setup test or full-screen test at a time on this PC.
- **Several builders at once:** each task of a group works in a Git worktree of its own (`build/work/<task>`, branch `v2-<task>`) and commits there. When all tasks of a group are done, one worker
  joins the branches into `version-2`, builds everything and runs all tests before the next group starts. Programs that open windows, the installer or its preview run through `build/plan/turn.py`, one at a time.
- Between groups 1 and 3 the checks of `app_preview` and `window_preview` may fail where a place moved. Task 6 and task 8 make them green again; nobody removes a check to get there. **Now that group 2 is joined these are known; anything else is yours:**
  - `window_preview`: `the_view_follows_what_the_user_does` and `a_removed_file_does_not_open_the_video_view` click at fixed places for rows of 24 (`window_checks.inl`, `doubleClickRow` and the one click), and rows are 38 high now and lie elsewhere. Task 8. All other programs: none.
  - `window_preview` ends now and then (about 1 run in 20, 1.0.0 too) with 0xC000041D before its last line: freed memory in `VideoHost`. Run it again. Task 8 repairs it.
  - `app_tests`: `a_held_key_runs_and_stops_exactly` fails while another program uses the graphics card's video decoder (1.0.0 too): the exact jump before it then takes more than 300 ms, and the first tap rightly shows a key frame first. The end-to-end check "picture follows fast on 1080p" (at most 350 ms) suffers in the same way: 369 ms or more then, 264 with a worst of 285 when it is free, with both versions. Look at `utilization.decoder` in `nvidia-smi` and repeat them when it is 0.
  - `player_tests`: `mouse_and_keyboard_stay_with_the_host` fails when another window lies on top of the test window. Repeat it.
  - `updater_tests`: `download_tries_again_after_a_failure` fails in whole runs on this PC, in 1.0.0 too, and passes alone. See task 9.
- **Groups 1 and 2 are joined** (tasks 1 to 7). Where this plan and the headers differ, the headers in `src/` are right; the interfaces below were brought in line with them.
- `turn.py` loses the output of the window programs `app_preview`, `bars_preview` and `window_preview`: let a small Python script start them with `stdout` in a file. Give it the program with its whole path.
- **Pictures of glass:** a new layer has its blur a few frames after it is shown, so wait about 300 ms. `PrintWindow` now and then gives the blur of a window that is gone, while the screen is right: take pictures of glass that stands still with `settled()` (`tests/glass_scene.inl`), which repeats until three in a row are the same.
- Words on glass must stay readable: at least 4.5:1 for `#f1f2f6` over a white picture, 3:1 for icons and quiet words. On glass quiet words are `textSecondary`; `textQuiet` (3.20) only for the shortcuts in menus and for a window that is not in front.

## What was proven before this plan (this PC: Windows 11 26200, RTX 4070 Ti)
| Fact | Where |
|---|---|
| Engine in composition mode with glass: arrow key 25.9 ms (1.0.0: 25.8), exact picture 637 ms (639), glass costs about 3 ms on an exact jump, 20 MB, 0.5 % of the graphics card; no lost pictures | `build/glass` |
| Without controls in the tree Windows can show the video as an overlay again (in 1 of 3 runs; in the other 2 it composed). With controls it always composes | `build/glass/run1.txt` to `run3.txt` |
| One swap chain can be content in the trees of two windows; a popup's glass shows the running picture **and** our own controls blurred, also half outside the main window | `build/plan/try.cpp`, `shared-*-soft.png` |
| A tree made with `topmost = TRUE` lies above a child window with its own flip chain; the mouse reaches the main window through that child (a child of our own thread that answers `HTTRANSPARENT`) | same, `print-over.png` |
| `PrintWindow(…, 2)` shows blur and controls, so the picture tests can stay | `print-pop.png` |
| Inter from memory: 1.3 ms to load, 2 to 4 ms for the first line; 400, 500 and 600 come out as such; `tnum` gives equal digits (34.35 wide for "00:11" and "08:88"); Cyrillic, Arabic, Hebrew, Japanese, Korean, Thai and Hindi come from Windows' own fonts without a missing sign | same |
| HDR10 and HLG in composition mode look as in the engine's window (largest difference 1/255), but only with `target-peak=80`; without it up to 81/255 | `build/glass/shots` |
| Task 3, read from the screen, 1.0.0 / engine's window / composition: exact 4K60 jump 627 / 627 / 628 ms, every one of 372 on the right frame; first picture after the start 314 / 316 / 309 ms; 1080p while playing equal tap by tap | keys tapped through `App::skip`, bare picture |
| **A trap:** with nothing drawn over a paused 1080p film, NVIDIA's driver clocks the decoder down after about 11 s of tapping (2130 to 1185 MHz): exact picture 370 instead of 245 ms. 1.0.0 without its message does the same; its message kept the clock up. With bars on the glass it stays up (244 to 267 ms, 1.0.0: 246 to 271) | the same, `nvidia-smi` beside it |
| Task 2, with the real engine in a throwaway program: its own chain shows in the main window and in two popups at once, and the engine still ends in 46 ms; above a disabled child with the engine's window in it the main window gets the mouse at 198 of 198 points | `build/shots/group1/glass-real-engine-*.png` |

**Not proven:** Windows 10, an HDR screen, other graphics cards, a graphics device that is really lost, a real screen at 150 %, battery use, and the 20 MB (they are not in the stored numbers; task 9 measures them).

## Review focus
1. Arrow keys hammered or held: while bars fade, the menu row is lit, the view changes, the file opens, in both ways of drawing. The sign adds up; the jump is exact. In an **open** menu Left and Right walk, as in 1.0.0.
2. The engine's swap chain is a bare address. It is made a reference exactly once, on the worker, between the start of the engine and its first command: the only moment at which the engine cannot
   free it meanwhile. Every later answer is only compared with it, never followed. No option of `vo`, `gpu-…` or `d3d11-…` is set after the start but `d3d11-composition-size`, which keeps
   the chain. If the output is lost all the same, the way out takes the picture out of every tree first. See "Chain" in task 3.
3. No blur, no Direct3D 11, transparency off, energy saver, high contrast, remote session, each also switched while a film runs.
4. Mixed scaling, a window or a menu dragged between monitors, full screen on the second one, device loss with glass on screen.
5. Click areas: nothing hidden takes a click; close reaches the corner of a maximised window; the upper 5 stay a resize edge otherwise; Snap Layouts.

## Tasks
| # | Group | Task | Files (only these) | Proof |
|---|---|---|---|---|
| 1 | 1 | Look of the toolkit: theme, Inter, glows, icons, base widgets | `src/ui/theme.h`, `gfx.h`, `controls.h`, `widgets.h`, `text.cpp`, `icons.cpp`, `painter.cpp`, `buttons.cpp`, `slider.cpp`, `timeline.cpp`, `search_field.cpp`, `list_view.cpp`; new `glows.cpp` (with the hole and the app tile), `segments.cpp`, `caption_buttons.cpp`, `inter.rc`, `assets/fonts/Inter.ttf`, `licenses/OFL-Inter.txt`; `CMakeLists.txt`, `tests/tests.cmake`, `tests/ui_gallery.cpp`, `ui_checks.inl`, `app_preview.cpp`, `library_checks.inl`; new `tests/popup_checks.inl`, `panel_checks.inl`, `panel_pictures.inl` | `ui_gallery --test`, gallery pictures |
| 2 | 1 | Glass: composition tree, layers, fallbacks | new `src/ui/glass.*`, `stage.*`, `layer.*`; `surface.*`, `window.*` (with the class `Widget`), `widget.cpp`, `window_impl.h`, `devices.cpp`, `internal.h`; new `tests/glass_tests.cpp`, `glass_scene.inl`, `glass_checks.inl`, `glass_pictures.inl` | `glass_tests` |
| 3 | 1 | Engine in composition mode, messages, places | `src/engine/player.*`, `engine_options.*`, `mpv_api.*`; new `src/engine/engine.*` (the engine from loading it to its end, taken out of `player.cpp`), `screen.*` (HDR), `drawing.h`; new `src/core/test_switches.*`, `src/app/message.h`, `places.h`; `src/app/app.h`, `app_impl.h`, `app.cpp`, `app_playback.cpp`, `app_effects.cpp`, `commands.*`; `tests/player_tests.cpp`, `player_subtitles.inl`, `player_security.inl`, `player_stage.h`, new `player_drawing.inl`, `app_tests.cpp`, `app_stage.h`, `app_command_tests.cpp`, `core_tests.cpp`, `fake_app.cpp`; the 2.0 design (section "Security") | `player_tests`, `app_tests` |
| 4 | 2 | Menus, tooltips, panels | `src/ui/menu.*`, `panel.*`, `tooltip.cpp`; `src/app/effects_pages.*`, `picture_page.cpp`, `geometry_page.cpp`, `subtitle_page.cpp`, `audio_pages.cpp`, `effects_panels.*`, `about_panel.*`, `notice_panel.*`; `tests/popup_checks.inl`, `panel_checks.inl`, `panel_pictures.inl` | checks, pictures |
| 5 | 2 | Control bars, glass title, menu row, sign | `src/app/control_bar.*`, `menu_bar.*`; new `glass_title.*`, `sign.*`; new `tests/bars_preview.cpp`, `bars_checks.inl` | `bars_preview --test`, pictures |
| 6 | 2 | Playlist view | `src/app/library_view.*`, `library_sidebar.*`, `library_rows.*`, `library_notices.*`, `path_bar.*`; new `library_layout.*`, `toolbar.*`; `tests/app_preview.cpp`, `library_checks.inl` | `app_preview --test`, pictures |
| 7 | 2 | Installer, removal, version 2.0.0, licences, update from 1.0.0 | `src/setup/setup_window.*`, `setup_controls.*`, `install_window.*`, `remove_window.*`; `VERSION`, `THIRD-PARTY-NOTICES.txt`, `scripts/release-checks.ps1`; `tests/setup_preview.cpp`, `setup_tests.cpp`, `setup_scripts.ps1`, new `tests/data/v1/*` | `setup_preview --test`, `setup_tests`, `setup_scripts.ps1` |
| 8 | 3 | Main window: views, life of the bars, full screen, engine window as the way out | `src/app/main.cpp`, `main_window.*`, `main_window_impl.h`, `main_window_input.cpp`, `window_frame.*`, `video_host.*`, `video_view.*`; new `bars_life.*`; gone: `title_bar.*`, `hud.*`; `src/ui/theme.h` (old names go); `tests/window_preview.cpp`, `window_checks.inl`, `player_end.cpp`, `window_shot.h` | `window_preview --test`, running player |
| 9 | 4 | End-to-end tests, measurements, README, pictures, package | `tests/e2e/*.py`, `docs/performance.md`, `docs/formats.md`, `docs/screenshots/*`, `README.md`; small repairs anywhere, since it runs alone | e2e suite, table against 1.0.0, `dist\AtomPlayer-Setup-2.0.0.exe` |

Group 1 is what everybody shares and runs first, its three tasks side by side. Then 4 to 7 side by side, then 8, then 9. After 9 an independent review
(code, look, security) and its repairs, as for 1.0.0.

---

## Task 1: look of the toolkit
**First step, a pure move, all tests stay green:** the checks of menus, panel and tooltip go from `ui_checks.inl` to `popup_checks.inl`; those of the effects panels from
`library_checks.inl` (from L347) to `panel_checks.inl`; the panel states of `app_preview.cpp` to `panel_pictures.inl`. `tests.cmake` gets `glass_tests` (atom_ui, atom_core,
d3d11, dxgi) and `bars_preview` (like `app_preview`), which appear once their sources exist, and `player_tests` a TIMEOUT of 900 (it runs both ways of drawing). `struct Panels` gets a pretend App of its own
instead of deriving from `struct Library`, so that tasks 4 and 6 do not change the same helper. Tell nobody to wait: do this in the first minutes.
**`internal.h` is task 2's.** Task 1 needs nothing there: `drawGlows`, `punchHole` and `drawAppTile` are free functions in `gfx.h` that draw through `Painter::raw()`, the font collection stays inside `text.cpp`
(`releaseFonts` also unregisters the memory loader), `drawIcon` and `font()` keep their signatures.

**Font.** Copy `Inter.ttf` from the assets of Dusk (place in `notes/PROGRESS.md`) unchanged (876,576 bytes, sha256 `29160a80ff49ddcab2c97711247e08b1fab27a484a329ce8b813d820dc559031`)
and `OFL-Inter.txt` beside it to `licenses/`. `inter.rc`: `INTER RCDATA "../../assets/fonts/Inter.ttf"`, joined to every program by
`target_sources(atom_ui INTERFACE …)`, because a static library loses resources. Load with `IDWriteFactory5::CreateInMemoryFontFileLoader` right from the resource
(with an owner object: no copy), `IDWriteFontSetBuilder1::AddFontFile`, `CreateFontCollectionFromFontSet`. Anything fails: "Segoe UI Variable Text", then "Segoe UI",
as in 1.0.0. Other scripts come from Windows by themselves. No subset, no file on disk, never installed. Expected: +0.86 MB for each of the three programs.

**Theme** (`theme.h`, new names). The colour names of 1.0.0 stay as aliases in one marked block with the nearest new value, so that everything builds; the old sizes (`titleBarHeight`, `menuBarHeight`, `headerHeight`,
`controlBarHeight`, `sidebarWidth`, `rowHeight`, `radius`, `panelRadius`) keep their old values, because the old views stand on them until their task. Every task leaves no old name and no `rgb(0x` in its own files; task 8 removes the block.
**As it is now:** only what `title_bar.cpp` uses is left in the block (`titleHighlight`, `titleTop`, `titleBottom`, `close`, `minimize`, `zoom`, `lightInactive`). It goes together with that file.

| Names | Values |
|---|---|
| `window`, `glowRed`, `glowBlue`, `glowBrown` | `19191b`, `7a514b`, `43577c`, `40362f` |
| `windowEdge` | white 16 %: the border that Windows draws around a window (`DWMWA_BORDER_COLOR`), mixed with `window` as in `SetupWindow::dressFrame` |
| `sheet`, `sheetTop`, `sheetBottom`, `sheetEdge`, `hairline`, `hairlineStrong` | `1e1f21`, `2a2b2c`, `292a2b`, white 7 %, `e4e7ee` 8 %, 10 % |
| `sidebarTop`, `sidebarBottom`, `sidebarEdge`, `sidebarText`, `sidebarIcon`, `sidebarCaption` | white 8 %, 2 %, 12 %, `fbeee9`, `e6d3cb`, `dcc9c1` |
| `card`, `cardEdge` | `1c1a1c` 50 %, white 9 % |
| `accent`, `accentHover`, `accentDown`, `accentEdge`, `accentShadow`, `onAccent` | `1570ee`, `1267dc`, `0f59c0`, white 28 %, `1874f4` 60 %, `ffffff` |
| `accentBar`, `accentText`, `accentPill`, `accentPillText` | `4a95ff`, `9cc6ff`, `1874f4` 38 %, `b9d6ff` |
| `rowOn`, `rowOnEdge`, `rowHover`, `rowOnInactive` | `1874f4` 30 %, `5fa3ff` 60 %, white 5 %, white 10 % |
| `loop`, `loopFill`, `loopPill` | `ffd25c`, the same 32 %, 20 % |
| `danger`, `music`, `closeHover`, `focusRing`, `drop` | `ff9d98`, `ff8f8a`, `fe4c46` 90 %, `9cc6ff`, `9cc6ff` |
| `track`, `trackOnGlass`, `volumeFill`, `volumeFillOnGlass`, `knob` | `e4e7ee` 16 %, 18 %, `cfd1d8`, `f1f2f6`, `ffffff` |
| `controlHover`, `controlDown` | white 13 %, 7 % |
| `segments`, `segmentOn`, `field`, `fieldEdge`, `fieldHint`, `keycapEdge` | black 24 %, `484949`, black 26 %, `e4e7ee` 10 %, `a3a5ab`, `e4e7ee` 18 % |
| `text`, `textSecondary`, `textQuiet`, `textDisabled`, `glyph`, `glyphDisabled` | `f1f2f6`, `cfd1d8`, `b7b9c0`, `f1f2f6` 38 %, `f1f2f6`, `f1f2f6` 35 % |
| Sizes | `margin` 6, `gap` 6, `sidebarWide` 164, `sidebarSmall` 44, `sheetRadius` 11, `toolbar` 44, `titleBlock` 53, `row` 38, `rowInset` 6, `rowRadius` 9, `footer` 52, `glassInset` 10, `glassTitle` 40, `glassBar` 80, `controlRadius` 8 |

On the blue only `onAccent`: pure white has 4.58:1 there, `f1f2f6` only 4.09. Hover gets darker, not lighter, for the same reason.

**Text styles** (size/weight): Body 12/400, Medium 12/500 (new), BodyStrong 12/600, Small 11/400, SmallMedium 11/500 (new), Heading 11/600, Title 12/600, Name 13/600 (new), Page 15/600 (new), Time
12/500 with `tnum`, TimeSmall 11/400 with `tnum` (new), Large 17/600, Display 22/600.

**Icons:** all 35 drawn anew by hand as lines on a 24 grid, 2 wide (as in the mockup), round ends and joins, and new: `Back10`, `Forward10` (arrow with a "10" that is part of the drawing and readable from
16 up), `Menu`, `Subtitles`, `Maximize`, `Restore`, `Enlarge`. Play is an outline, as in the mockup. Do not take over the outlines of Tabler (the mockup's icons). Their size was measured against the mockup at 200 %: the same to 2 px, sliders 3 px wider. Line width in px: `max(1, 2 × size/24 × scale)`.

**Font, as built:** Inter costs 10 to 13 ms at the first line, so `initGraphics()` calls `prepareFonts()`, which reads it on a second thread while the devices are made. Nobody else has to. First paint of the gallery: 39 ms, 1.0.0 33 (medians of 9).

**Drawing:** `void drawGlows(Painter&, Size window)`: radial, 330x270 at (50, -10) red, 150x170 at (0, 66 %) blue, 150x110 at (165, 60 %) brown; the places in x and y stay, the sizes do
not grow with the window. `void punchHole(Painter&, Rect, float radius)`: makes our pixels transparent with a smooth edge (copy blend). `void drawAppTile(Painter&, Rect)`: 26, radius 8, `5a5b5b` to `2f2f30` at 150 degrees,
light upper edge white 30 %.

Also in `gfx.h`: `drawAccentShadow(Painter&, Rect, radius)` (reaches `shadowReach` = 16 beyond the box) and `fillTopLight(Painter&, Rect, radius, Color)`, for everything blue that is no button, such as the chosen entry of the sidebar.
`Wrapped measureWrapped(std::wstring_view, TextStyle, float width)` gives size and number of lines of a text as `textWrapped` breaks it; `measureText` stays the width of one line.
`theme.h` has more names than the table, so that no file needs a colour of its own: `rowBoth`, `rowBothEdge` (playing and selected), `countPill`, `countPillText`, `countPillQuiet`, `tileVideo`, `tileMusic`, `tileFolder`, `tileDanger`, `button`, `buttonEdge`, `checkEdge`, `onLoop`,
`knobDisabled`, `segmentHover`, `scrollThumb…` and others. Look there before you ask for one.

**Widgets** (`widgets.h`; the old ones keep their interfaces):
```cpp
class Button : public Widget { public: std::function<void()> onClick; };           // base of the next three: press, release, shadow
class PushButton : public Button { std::wstring text; bool isDefault; std::optional<Icon> icon; float preferredWidth() const; };   // default: accent with shadow and light edge; else white 8 %, edge 12 %
class PlayButton : public Button { static constexpr float kSize = 34; void setPlaying(bool); };          // round, accent, takes clicks in the circle only
class IconButton : public Button { IconButton(Icon, float iconSize = 16);           // nothing until hovered, then controlHover, 8 round
    void setIcon(Icon); void setOn(bool); bool on() const;                          // on: accentText, on and hovered: accentPillText
    float hitInset = 6; float preferredWidth() const; };                            // the BOUNDS are the body: 28 x 28 for an icon of 16. Clickable hitInset around the icon, at least the bounds
class Segments : public Widget { explicit Segments(std::vector<std::wstring>); std::function<void(int)> onSelect; int selected() const; void select(int);
    static constexpr float kHeight = 27; float preferredWidth() const; Rect segmentBounds(int) const; };  // changes on release; never takes the arrow keys
class CaptionButtons : public Widget { enum class Button { None, Minimize, Maximize, Close }; explicit CaptionButtons(bool withMaximize = true);
    static constexpr float kWidth = 36, kHeight = 28; float preferredWidth() const; std::function<void(Button)> onButton;
    Button buttonAt(Point) const; Rect buttonBounds(Button) const; void setMaximized(bool); void setActive(bool);
    void maximizeHover(bool); void maximizePress(bool down); };                     // for the WM_NC mouse messages of the middle button. No tooltips yet
Timeline: bool onGlass; Point pointAt(fraction); Rect gripBounds(bool isA);     Slider: bool quiet, onGlass; Point pointAt(value);
ListView: Rect rowBounds(size_t row); bool windowActive;                        SearchField: std::wstring shortcut = L"Ctrl F"; Rect clearBounds();
```
- `CaptionButtons` draws from the **lower left** of its bounds; room above and to the right belongs to the button beside it. In a maximised window its bounds go into the corner of the screen.
- `ListView` paints fill and edge of a row by itself and hands `paintRow` the inset body (6 from each side, 38 high). New in the model: `virtual bool current(size_t row) const` for the row that plays. `Tabs` is gone, `Segments` has taken its place.
- A quiet slider shows its knob only while hovered or dragged. An upright slider fills from the bottom.
- `setVisible` and `setEnabled` of any widget, also of one that holds others, repaint the shadows in it too. A control that is disabled while pressed gets `onCaptureLost()` instead of the release; nobody has to think of it.

Timeline: track 4, knob 12, hit height stays 22, section `loopFill` 10 high with edges of 2 in `loop`, grips of 10 that win over the knob, letters A and B only on hover or while dragged. Slider: the same track; `bool quiet`
fills with `volumeFill` instead of `accentBar`; mark at the notch. List: rows `theme::row`, no stripes, inset 6, radius 9, scroll bar as today. Search field: magnifier 14, hint left, keycap "Ctrl F" that gives way to the
clear button. A widget that paints beyond its bounds calls `invalidate(bounds().inset(-reach, -reach))`; what lies beside it repaints the shadow only if a child as large as the shadow paints it, as in `Button`.

**Tests:** all of `ui_gallery --test` with places taken from the widgets; new: `segments_change_on_release_and_leave_the_arrow_keys`, `inter_is_built_in` (family "Inter" for three weights, no file opened), `text_falls_back_without_inter`,
`digits_have_one_width`, `other_scripts_are_drawn` (no missing glyph in seven scripts), `every_icon_draws_at_every_size` (8 to 40, at 1, 1.5, 2, 3), `words_have_contrast` (the pairs of the table on sheet, sidebar, blue, row, solid glass:
4.5:1, icons 3:1, disabled ones excepted; in the sidebar on the glow that really lies behind each word), `a_hole_is_transparent`, `a_shadow_leaves_nothing_behind`. `--measure`: start-up at most 8 ms slower than `build/v1/ui_gallery.exe --measure`.

**Pictures:** the gallery at 100, 150, 200 %: buttons, switch, rows, track with section, search, icons at 12 to 24, beside the same parts cut from `mockup-*.png`.

## Task 2: glass
Everything lies in one tree per window, made by `Stage` with one shared device (`DCompositionCreateDevice3`, found by `GetProcAddress` in System32's `dcomp.dll` like today's; `IDCompositionDevice3` by QueryInterface).

**Order in a window, back to front:** ground (black, one pixel stretched) - picture - base (the window's own pixels) - for every layer: its glass, then its pixels.
The base is the widget tree without its layers. It can be left out; then its buffers are given back. So the video view costs two small layers instead of a full-size surface, and nothing while they are away.

```cpp
// glass.h
struct GlassConditions { bool transparency = true, highContrast = false, energySaver = false, remote = false, blurWorks = true; };
constexpr bool glassAllowed(const GlassConditions& c) { return c.transparency && !c.highContrast && !c.energySaver && !c.remote && c.blurWorks; }
GlassConditions glassConditions();            // read again when Windows says that something changed, never on a timer
void forceGlass(std::optional<bool>);         // tests and ATOM_TEST, as forceScale
namespace glass { tint = rgb(0x26272B, .54f), solid = rgb(0x26272B), edge = white 12 %; dim = .64f, blur = 18, radius = 12, barShadow = 32, menuShadow = 24, panelShadow = 32, shadowOpacity = .6f; }
// layer.h                                    // the bounds are the glass box; hidden at first; its shadow lies outside the bounds
class Layer : public Widget { public: explicit Layer(float shadow = glass::barShadow); void show(int ms = 0); void hide(int ms); bool shown() const; };
// window.h
Params::overChildren   // our pixels lie above child windows (target with topmost = TRUE). Default false, as today. A hole also needs Params::transparent
Params::glassMargin    // a popup whose box, this far inside, lies on glass of the main window's pixels. Order in Params: transparent, overChildren, glassMargin, activates
void showBase(bool);
void setPicture(IDXGISwapChain*, RECT px, bool scaled = false);     // null or an empty RECT: none. scaled: until the engine has the new size (change of view)
void setGround(bool);                                               // off while a child window shows the picture: glass is solid then
class Window::Batch { explicit Batch(Window&); };                   // all changes while it lives reach the screen in one Commit, with the repaint
// Widget
void invalidate(Rect);                                              // a part of the widget, or more than it
```
- **What users of a layer have to know:** a class of its own that overrides `paint()` calls `Layer::paint()` first. A click on bare glass goes to the layer and, if that does not handle it, to its parent, never to a widget beside the layer that lies under it. A layer cannot hold another layer. It may rebuild its children while it is shown or fading.
  `Widget::setVisible` on a layer is `show()` / `hide(0)`. A second `hide()` does not start the fade again; `show()` during a fade turns it round.
- **What users of a glass popup have to know:** the window paints shadow, tint and edge of the box itself, **before** `onPaint()`. So a menu or panel with `glassMargin` drops its own `drawShadow`, ground and edge. The box is the client area less the margin.
- Every call outside a `Batch` reaches the screen at once, for popups too. What `onLayout` does during `WM_SIZE` is one Commit with the repaint. New pixels in a chain that is already shown appear when they are presented, not with the Commit.
- **Glass of a layer:** a visual with `IDCompositionRectangleClip` (radii 12 × scale); in it black, then a visual with `CreateGaussianBlurEffect` (`SetInput(0, nullptr, 0)`, border HARD, deviation 18 × scale), dimmed to
  `dim` by a black sheet of 36 % on top of the copies (the same result as an opacity, with one picture less); in that the picture's chain and, if shown, the base's chain, clipped to the box grown by 3 deviations. Above it the layer's own premultiplied chain (WARP): shadow only outside the box, tint, edge, content.
- **Why `dim`:** tint 54 % alone gives `f1f2f6` 3.07:1 over a white film. With the blurred picture at 64 % over black: `text` 5.61, `textSecondary` 4.11, `accentText` 3.56, `textQuiet` 3.20, and on the pills of the bars `loop` on `loopPill` 3.10,
  `textSecondary` on `controlHover` 3.03. (At 70 % the pills have 2.87 and 2.78, `textQuiet` 2.88: too little.) An icon that is on and hovered takes `accentPillText`, because `accentText` has only 2.63 there. Over dark pictures nothing
  changes. Glass over a bright scene is therefore darker than in the mockup. On purpose.
- **Glass of a popup:** the same, border SOFT, over opaque `glass::solid`. In the blurred visual lies black in the shape of the main window and over it, at `dim`, copies of its picture, base and shown layers, moved so that they lie exactly on it. (Straight on
  `solid` words would have less contrast than on a bar.) The source is always the main window, found with `GA_ROOTOWNER`: a submenu is owned by its menu and a dropdown by its panel, and their pixels are not copied. New places on `WM_WINDOWPOSCHANGED` of either window, new
  contents when a chain of the main window is replaced (picture, base after a resize, device loss); a popup lets go of the picture in the same Commit as the main window. Parts outside look solid. If the picture is in a child window: solid.
- **Fading:** one `IDCompositionEffectGroup` on glass and pixels of a layer; `Window::fadeTo` as today for whole windows. After fading out the layer leaves the tree and frees its buffers. `hide()` ends clicks at once.
- **Input:** hit testing stays in the one widget tree; a layer that is not shown is not hit. `Widget::invalidate()` (`widget.cpp`) goes to the nearest layer or the base. A layer that is not shown only remembers that it is out of date: it draws nothing and commits nothing until `show()`. Repaints stay partial.
- **Solid:** `glassAllowed` false: no clip visual, `solid` as ground, edge and shadow as before. Sources: `EnableTransparency` below `HKCU\…\Themes\Personalize` and `SPI_GETHIGHCONTRAST` at `WM_SETTINGCHANGE`/`WM_THEMECHANGED`;
  `RegisterPowerSettingNotification` (user32) with `GUID_ENERGY_SAVER_STATUS` (Windows 11 24H2 and later, also on mains; `winnt.h` names it as the successor) **and** `GUID_POWER_SAVING_STATUS` (older Windows); `SM_REMOTESESSION` at start and `WM_DISPLAYCHANGE`. Changes while running take effect at once in every window.
- Chain of a layer: BGRA8, premultiplied, two buffers, flip-sequential, its box plus shadow, cut to the client area. Device loss rebuilds all.

**Tests** (`glass_tests.cpp`, own small windows on a moving test picture, `PrintWindow`): `glass_shows_what_is_behind_it`, `glass_is_solid_when_windows_says_so` (all five conditions, also switched while shown), `words_on_glass_can_be_read` (white, black,
stripes; on a layer and on a popup, measured in the picture: 4.5:1 for `text`, 3:1 for `textSecondary`, `textQuiet` and the pills), `a_hidden_layer_takes_no_click_and_no_memory` (and draws nothing while its widgets change), `two_layers_fade_apart`, `a_layer_repaints_only_itself`, `the_window_without_base_shows_the_picture`,
`a_popup_blurs_the_main_window_at_the_right_place` (moved, half outside, 1.5, a submenu, a dropdown of a panel), `a_new_picture_chain_reaches_every_glass`, `controls_lie_above_a_child_window` (and the main window gets the mouse), `layers_survive_device_loss`, `nothing_is_committed_without_a_change`. As built there are 27, also for resizing, fading popups, layers in hidden parts, a picture without room and leaks. `glass_tests --pictures <folder>` and `--measure` exist too.
A dropdown of a panel is checked only as a popup owned by a popup; task 4 looks at the real one.
All window tests of `ui_checks.inl` still pass unchanged, `child_window_is_above_our_pixels` too (default).

## Task 3: engine, messages, places
```cpp
// player.h
enum class Drawing { Window, Composition };
void start(HWND videoHost, HWND notifyWnd, UINT notifyMsg, Handler, const std::wstring& logFile = L"", Drawing = Drawing::Window);
Drawing drawing() const;                      // may have become Window
void setPictureSize(SIZE px);                 // Composition: what the engine draws; the newest wins
IDXGISwapChain* picture() const;              // Composition: our own reference; null before the first output
SIZE pictureSize() const;                     // what it has now. Do not ask the chain itself: the engine may be changing it on its thread
void screenChanged();                         // WM_DISPLAYCHANGE, or the window is on another monitor: looks for HDR, not on the UI thread
PlayerEvent::PictureChanged                   // another chain, another size of it, or another way of drawing
PlayerEvent::Message                          // text for the user (a refused subtitle file)
// app.h                                      // the window sees only App, so App hands the picture on
void start(HWND videoHost, HWND notifyWnd, UINT playerMsg, UINT updaterMsg, const std::wstring& testFeed, std::span<const PublicKey> testKeys = {},
           Drawing = Drawing::Window, SIZE picture = {});   // both new ones with defaults: main_window.cpp and app_preview.cpp build and play unchanged until task 8
IDXGISwapChain* pictureChain() const;  Drawing drawing() const;  void setPictureSize(SIZE px);  SIZE pictureSize() const;  void screenChanged();
Change bit kPictureChain = 4096               // PictureChanged arrived (kPicture is taken in app_effects.cpp). fake_app.cpp gets the same
```
- **Options for Composition, before `mpv_initialize`:** `d3d11-output-mode=composition`, `d3d11-composition-size=WxH`, `gpu-context=d3d11` alone (with `win` the engine opens a loose window), `target-peak=80` on an SDR screen, `force-window=immediate` (see "Chain"), no `wid`.
  `requiredOptions()` and every other option stay as they are.
- **Chain:** what happens when the output is lost was looked up in the engine's source at our version and provoked with a small program:
  - The engine never builds an output again by itself. After a lost graphics device it goes on without a word: presenting fails, the error is ignored, the picture stands still and the sound plays on.
  - The next change of the picture's size then fails (`ResizeBuffers`). The engine frees the output **on its own thread**, before it says anything; the file ends, or plays on without its picture. Only the **next** file gets a new output, at another
    address. So an address that was just asked for may already be freed when we follow it. Asking in the same turn does not help, and in the engine's own callback nothing may be asked.
  - With `force-window=immediate` the output is made inside `mpv_initialize`. Nothing has been asked of the engine yet, so nothing can make it give the output up. There, on the worker, `display-swapchain` is read and referenced at once. It costs nothing: with `yes`
    the output comes at the same time (about 190 ms), only later in the order.
  - From then on our reference keeps the chain alive, and its address stays taken. At every `MPV_EVENT_VIDEO_RECONFIG` the address is asked for again (`mpv_get_property_async`) and **only compared**: another one, or none, means that the output is lost. It is never followed.
  - `d3d11-composition-size` keeps the chain. A new size of it is known from `osd-dimensions`.
- **`PictureChanged` never gets lost:** it belongs to the engine, not to a file. `forgetFile()` keeps it like `Ready`, and `App::Impl::handle` passes it on before the line `if (file == File::None) return;`. (`Message` belongs to the file and may go.) On the way out it comes with null first. At closing it
  cannot reach the window, because `App::shutdown()` clears the listeners before the engine ends: there the window lets go by itself (task 8).
- **Way out:** taken once, by the first of: the engine does not start in this way or has no chain then (no Direct3D 11), a file ends with `MPV_ERROR_VO_INIT_FAILED`, the comparison above finds another chain or none, or the graphics device of the chain says that it was removed
  (asked when a new position arrives, so nothing polls). At the start the worker simply sets up a second engine with `Window`; nothing has been asked of the first. Later: take the picture out (`PictureChanged` with null), end this engine on a thread of its own, start one with `Window`,
  ask again for everything that was asked (file, position, sound, effects, tracks). The file is opened at its place (`start=`), not opened and then sent there: a jump in the moment after a choice of tracks lands at the next key frame (measured, in 1.0.0 too). The user sees the same file go on; nothing is reported twice. Once per run, no message to the user, one log line `drawing way=window why=…`.
- **What the user wants outlives the way out**, also what he does while the other engine starts: pause and speed are set before anything is observed (else a paused film looks for a moment as if it played), a jump away from the end takes back `atEnd`, tracks and subtitle files chosen
  last win, and subtitles that are off stay off. Tests: `a_lost_output_keeps_the_last_wishes`, `a_lost_device_is_noticed` (`pretendDeviceLost`, as no safe call can remove a device).
- **HDR screen:** if the window's monitor runs in HDR at the start (`DisplayConfigGetDeviceInfo`, advanced colour on), use `Window` from the beginning: HDR then looks as in 1.0.0, the bars are solid. Asked on the worker, not on the UI thread. Asked again at `WM_DISPLAYCHANGE` and when the window reaches another monitor: if HDR came, the way out is taken with the next file that is opened, not in the middle of one. It never goes back within a run.
- **Display on:** `SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED)` on the UI thread while a file plays, `ES_CONTINUOUS` on pause, end, stop and shutdown; in both ways of drawing.
  1.0.0 leaves this to the engine's window. Measured with `CallNtPowerInformation(SystemExecutionState)`: for a film, a film without sound and a sound file alike it keeps display and PC on while it plays, and lets go on pause, at the end and when closed. 2.0 does the same.
- **No text in the picture any more:** `showMessage`, `messageStyle`, `messageSize`, `forceMonitorScale` and the `osd-font…outline` options go; `osd-level=0`. Subtitles stay as they are.

```cpp
// message.h                                              // App: const Message& message() const;  Change bit kMessage = 2048
struct Message { enum class Kind { Back, Forward, Start, End, Volume, Muted, Speed, Repeat, Loop, Track, Picture, Warning } kind; std::wstring text, detail; int ms = 1200; unsigned serial = 0; };
// places.h                                               // px-free: DIPs of the window
using PlaceSink = std::function<void(std::string_view name, ui::Rect)>;                     // every bar and view: void places(const PlaceSink&) const
// test_switches.h
bool testSwitch(std::string_view word);                   // ATOM_TEST=bare,solid,engine-window. Unknown words mean nothing
// commands.h
std::vector<ui::MenuItem> wholeMenu(const App&, bool fullscreen, bool libraryShown);        // the seven menus as submenus: menu button and right click
std::vector<ui::MenuItem> subtitleMenu(const App&);       // Off, tracks, line, "Add subtitle file…"
std::vector<ui::MenuItem> effectsMenu();                  // "Video effects…  Ctrl+E", "Audio effects…  Ctrl+Shift+E"
struct CommandHost { … virtual bool effectsOpen() const { return false; }  virtual int popUp(RECT avoid, const std::vector<ui::MenuItem>&) { return 0; } };
```
- `Message` of a skip: text "+30 s" (sums as today), "Start" or "End"; detail "10:12 / 22:05". All other sentences of section 12 of the map keep their words. They now also come for sound files. While nothing is open there is no message, as today. Texts stay in `app*.cpp`, the picture of the sign is task 5.
- `ATOM_TEST`: `bare` keeps bars and signs off the picture, `solid` = no blur (`atom_ui` does not know `core`: `main.cpp` calls `ui::forceGlass(false)`), `engine-window` = the way out. It can only choose between built-in ways. Write that, the display request and "no new DLL" into a section "Security" of the 2.0 design.
- Place names: `open folder subtitles menu search update minimize maximize close title nav0..3 card picture pathback list row0 repeat0..2 previous back play forward next stop ab time track left speaker volume percent sliders view full sign menu0..6`.
- Order and first letters of all menus stay ("V, M, Enter" mirrors).

**Tests:** all of `player_tests` run once per way of drawing; without an argument, as `ctest` and `package.ps1` call it, both one after the other; `--drawing window|composition` picks one. What the composition stage needs of `d3d11` and `dcomp` it links in `player_stage.h` (`#pragma comment(lib, …)`), because `tests.cmake` is task 1's. The engine option test knows the new ones; only the message-size tests go. New: `composition_shows_the_exact_frame` (frame number from our own window, 20 jumps),
`a_lost_output_is_noticed` (24 lost outputs, each with our reference still good and the picture taken out first), `an_opened_file_does_not_lose_the_chain` (load, stop, load within one turn), `no_direct3d_falls_back_to_a_window`, `a_lost_output_goes_on_in_a_window` (file, position, volume, rotation, tracks kept), `a_new_size_reaches_the_engine`, `the_chain_is_gone_before_the_engine`, `the_display_stays_on_only_while_a_file_plays`,
the hostile files in composition mode (all of `player_security.inl`, by running everything in both ways); they are in `player_drawing.inl`. In `app_tests` (they run in Composition, `--drawing window` picks the other way): `the_chain_reaches_the_app_without_a_file`, `messages_keep_their_words`, `quick_taps_add_up_in_the_message`, `a_sound_file_has_messages_too`; `core_tests`: `test_switches_are_a_closed_list`.
Colours: HDR10, HLG and SDR clip in both ways at most 2/255 apart (it was 1/255 in the glass test).

## Task 4: menus, tooltips, panels
Answers for 17, 21, 50, 51, 52, 53, 57 (texts), 58 and 59 (window titles stay) of map section 17.
- **How glass comes in:** `Params::glassMargin = glass::menuShadow` or `glass::panelShadow`; then `drawShadow` and the own ground and edge go (the window has painted them before `onPaint()`), and places count from the box, the client area less the margin. Colours of the old block (`menu…`, `panel…`) go too.
- **Menu:** glass popup, margin `menuShadow` 24, radius 12, padding 6, item 28, radius 8, separator 9, check column 24, shortcut right in `textQuiet`. The item under the pointer is solid `accent` with `onAccent`, its shortcut too. Disabled `textDisabled`. Behaviour, keys,
  scroll strips, walking and `trackMenu…` signatures stay. Dropdown lists use the same.
- **Tooltip and value bubble:** solid `glass::solid`, edge white 12 %, radius 8, Small, no blur (it is gone in a second). Times as today: 500 ms.
- **Panel:** glass, margin 32, radius 12, title line 38 (Title, left at 14; `Close` at the right, 28x28), drag by the title, place, memory, fade in 120 ms and `Esc` as today. Interface unchanged; `content()` gives the area.
- **Video Effects** 404x268 with `Segments` instead of tabs: Picture, Rotate and crop, Subtitles. **Audio Effects** becomes one page of 404x360: Boost with value pill (`accentPill`; "Muted"), slider 0 to 200 with the mark at 100, the sentence about the limiter only above 100 %; then
  Equalizer with switch, presets ("Custom"), Reset; preamp set apart, ten bands, upright tracks 4 wide filled from the bottom, frequencies below, scale at the left. Both Resets stay. The titles stay "Video Effects" and "Audio Effects".
- Labels in Inter are wider: no text of a page may be cut at any scale.
- **About:** also names Inter and its licence. The LGPL line stays. **Notice:** one blue OK.
- **Tests:** `popup_checks.inl` and `panel_checks.inl` with places from the widgets; new `no_label_is_cut` (every page, 1, 1.25, 1.5, 2, 3), `the_audio_page_has_everything` (boost, limiter text, enable, presets, preamp, ten bands, two resets), `menus_are_solid_without_glass`.
- **As built:** `makeAudioPage` replaces the two pages for boost and equalizer; `kVideoEffects` and `kAudioEffects` (`effects_pages.h`) are the content areas; `EffectsTabs` holds the pages of Video Effects below `Segments` as wide as the page. `CommandHost::popUp` and `effectsOpen` do nothing by default: the main window has to override them (task 8).
- **Pictures** at 100, 150, 200 %: menu with submenu and hover over a bright film, Audio Effects beside the mockup's Sound panel, three pages of Video Effects, About, Notice; one set with `solid`.

## Task 5: bars and sign
Answers for 1, 3 to 14, 16, 19, 22 (glass title), 44 to 46, 58.
- **Parts that are there:** `PlayButton`, `IconButton` (the row's sizes are those of the icons; its bounds are 12 larger, so the gaps of this plan are measured between the icons), `Timeline` and `Slider` with `onGlass = true` on glass, `quiet = true` for the volume in both forms. The shadow of `PlayButton` reaches 16 beyond it.
  Glass, edge and shadow come from `Layer::paint()`; bars come with `show(140)`, go with `hide(260)`, the sign with `show()` and `hide(160)`. A bar that takes the wheel or a click on its bare glass handles it itself.
- **Until the sign is in the window (task 8) the player shows no messages at all**: no "+10 s", no volume, no refused subtitle file. The engine writes none any more. `App::message()` with `kMessage` has them; `serial` changes with every one, also when the words are the same.
- **ControlBar** keeps constructor and `refresh`; `hud` now means "floating". Both forms share the parts and `places()`. **As built:** `GlassBar(App&, CommandHost&)` is the layer of the floating form; `controls()` is the `ControlBar` in it, for `refresh(changes, libraryShown, fullscreen)`, `interacting()` and `places()`. The footer is a bare
  `ControlBar(app, host, false)`. It paints **no ground**: `LibraryView` paints gradient, line and round corners of the sheet's foot, and `footerSlot()` is the bar's place.
- **Footer** (52; the sheet paints ground `sheet` to `sheetBottom` and line `hairlineStrong`; padding 12 within the slot, gap 11): previous 16, back 20, play 34, forward 20, next 16, stop 16, A-B pill, time, track, time left, speaker 16, volume 84, sliders 16, video view (`Enlarge`) 16, full screen 16. If the track
  would get narrower than 90, these go in this order: volume shrinks to 46, previous and next, video view, A-B, sliders, time left, stop, time. Never: back, play, forward, track, speaker, volume 46, full screen.
  **Changed after the check:** in a window below 640, where no card with the picture leads back to the film, the video view goes last, after time (`keepWayToVideo`).
  Results that must come out: sheet 778 (window 960) everything, track about 210; sheet 498 (window 680) exactly the mockup's row; sheet 418 (window 480) back, play, forward, time, track, speaker, volume, video view, full screen.
- **Floating bar** (80 high, 10 from the edges; padding 12 14 9): line 1 time, track, time left; 9 below it line 2, gap 13: left repeat (icon with 1 for one file, `accentText` when on), A-B pill, subtitles, stop; middle previous 16, back 21, play 34, forward 21, next 16; right speaker,
  volume 84, sliders, full screen. The middle stays in the middle; what does not fit goes: volume to 46, previous and next, sliders, subtitles.
- A-B pill: `loopPill` with `loop` text 11/600, radius 6; off: `controlHover` with `textSecondary`; an icon that is on and hovered: `accentPillText`; "A-" while only A is set. Volume white, position blue. "120 %" stands beside the volume above 100 %. A click on the time left shows the whole length, and back.
- Sliders icon opens `effectsMenu()`, blue while an effects panel is open. Subtitles icon opens `subtitleMenu()`. Wheel anywhere on a bar changes the volume. Every icon has a tooltip with its key: "Forward 10 seconds (Right)".
- **GlassTitle** (layer, 40 high, 10 from the edges, padding 7 left, gap 9): app tile, name 12/600, update button as text, menu button, playlist button, `CaptionButtons`. `setTitle`, `setUpdate(text, tooltip)`, `setActive`, `setMaximized`, `isDragArea(Point)`, `captions()` (a reference), `places`;
  `onUpdate`, `onPlaylist`, `onMenu(RECT beside)` in px of the screen, `onScroll(const MouseEvent&)` for the wheel. With less than 160 for the name the update becomes a blue point on the menu button.
- **MenuBar** becomes a layer: floats in both views after Alt, F10 or Alt+letter, `kHeight` = 36, under the glass title or the toolbar, at the left. The video keeps its size. Interface as before; `setBounds` takes only as much of the width as the titles need; places `menu0` to `menu6`.
- **Sign** (layer, `void say(const Message&)`, `void place(ui::Rect area, bool overVideo, bool menuRow = false)`; `menuRow`: the menu row is shown, so the corner lies under it; `say` with the same `serial` again does nothing): skips 44 high, padding 16, gap 8, icon 22, text 15/600, detail 11 in `textSecondary`; its middle at 61 % of the width for forward and 39 % for back, upper edge at 40 % of the height. All other messages
  36 high, icon 16, text 12/500, at (10, 60) under the glass title; in the playlist view every message in the middle, 12 above the footer. One sign at a time; a new one replaces it. Comes at once without fading, stays `ms` after the last tap, goes in 160 ms.
- **Tests** (`bars_preview --test`): `the_right_controls_leave_first` (480 to 1920 in steps of 20, nothing overlaps, the three rows above), `every_state_of_the_repeat_and_ab_buttons`, `a_click_works_on_the_whole_control` (22 high at least), `quick_taps_change_one_sign`, `the_sign_is_there_within_a_frame` (< 16 ms),
  `a_message_never_lies_on_the_title`, `the_menu_row_floats_and_walks`, `bars_say_their_places`, `long_names_are_cut` (title of 300 letters, Arabic, Japanese).
- **Pictures** at 100, 150, 200 %: video window of the mockup (680x410, "Evening at the lake.mkv", 04:55, A-B 30 to 56 %, "+10 s"), the same at 1920x1080 and 480x320, paused, sound off, one file, over white and black, `solid`.

## Task 6: playlist view
Answers for 2, 15, 18, 20, 22 to 25, 28, 29, 31 to 43 and 58.
- **Known fault to repair here:** `List::rowAt` in `library_view.cpp` counts with half an old row (`theme::rowHeight / 2`, 12), but rows are 38 high: tooltips can belong to the wrong row or be missing. Use `rowBounds` or `theme::row`, with a check.
- **Parts that are there:** fill the window with `theme::window`, then `drawGlows`; `drawAppTile` for the tile; `drawAccentShadow`, `theme::accent` and `fillTopLight` for the chosen entry; `countPill…` for the pills, `tile…` for the tiles. `paintRow` gets the inset body with fill and edge already painted, so the columns are laid out
  anew. The model says with `current(row)` which row plays; the list then lights its body as this task wants it (plays, selected, both, not in front). `punchHole` needs a window with `transparent = true`.
- `LibraryView` now covers the whole client area. `library_layout.h`: `struct LibraryLayout { ui::Rect sidebar, sheet, toolbar, titleBlock, list, footer, captions; bool narrow; }; LibraryLayout libraryLayout(ui::Size, bool maximized);` For 960x620: sidebar 6,6 164x608; sheet 176,6 778x608;
  toolbar 44, title block 53, list 176,103 778x459, footer 176,562 778x52. Below a width of 640 the sidebar is 44 wide: icons with tooltips, no caption, no card.
- New: `footerSlot()` (where the main window puts the control bar: 1 within the sheet's edge, for 960x620 177,561 776x52), `captions()` (a pointer), `isDragArea(Point)`, `setUpdate(text, tooltip)`, `setMaximized(bool)`, `places`, `std::function<void(RECT)> onMenu` (px of the screen; an empty RECT where the card was clicked with the right button).
  `previewSlot()`, `onPreviewClick`, `dragOver`, `dropIndex`, `setWindowActive`, search and key functions stay. `Toolbar` is a part of the view; nobody else needs it. Whether a file is sound says `isSound(extension)` in `folder_reader.h`; keep the answer, it is slow. The view paints glows, sidebar, sheet and
  punches the hole for the picture (radius 7).
- **Sidebar:** tile and "Atom Player" (drags the window), Playlist, "My computer", Videos, Music, Downloads as in the mockup: rows 28, first at 45 below the sidebar's top; selected `accent` with `onAccent`, pill white with `0f57c2`, not selected: white 12 % with `sidebarText`. Card 113 high: picture 136x76, name, `Enlarge`; a click opens
  the video view, wheel and right click as today. Sound file: tile and name without a picture. No room: name only, then nothing.
- **Toolbar:** Open (blue, `Plus`), folder, subtitles (menu), menu; search 150, at least 60; captions. Update button left of the search; without room a blue point on the menu button, and the menu has the command as before.
- **Title block:** name of the section (Page), second line "8 files, 1 hour in total", only "8 files" while a length is unknown. No file is opened to find out. Rounded as in the mockup: under a minute "40 s", under an hour "25 min", then "1 hour", "2.5 hours". In a folder: back arrow, clickable steps in the second line. Right "Repeat" and
  the switch Off, One, All, in every section.
- **Rows:** all 38 high, also the playing one (the mockup has 37 and 42; the list needs one height). Tile 26: film `accentText` on 14 %, sound `music` on 14 %, folder white 8 %, failed `danger` with the warning icon and the reason as tooltip. Playing: `rowOn` with edge, blue tile with play, name 600, and from a sheet width of 420 on
  a block of 120: position, "of 22:05", bar. Selected: `rowOn` with edge. Both at once: ground 42 %, edge 100 %. Program not in front: `rowOnInactive`, no edge. A new position repaints only that block, at most once per shown second or px of the bar, and nothing if the row is not on screen.
- No column headings: sizes and times explain themselves.
- Empty list: dashed line in `drop`, "Drop media here", blue "Open media…". Notices, "Reading the folder…" after 300 ms, line and frame while files hover, reorder by dragging, scrolling at the edges: as today.
- **Tests:** all of `library_checks.inl` with places asked; new `the_layout_fits_every_size` (480x320 to 3840x2160), `the_repeat_switch_and_r_agree`, `the_total_is_told_only_when_known`, `a_position_repaints_only_the_playing_row`, `playing_and_selected_can_be_told_apart`, `the_menu_button_opens_all_seven`, `the_hole_is_where_the_picture_goes`.
  Budgets stay: 100,000 files < 50 ms per key, < 33 ms per paint.
- **Pictures** at 100, 150, 200 %: the mockup's playlist window (680x500, its eight files, Moonrise playing at 10:02 of 22:05, All), 960x620, 480x320, empty, folder inside a folder, search without a match, drop, not in front.

## Task 7: installer, version, licences, update
Answers for 54 to 57.
- Same windows (560x400, 480x340), pages, texts, keys, silent mode. Look: `window` with glows, strip of 40 for dragging with `CaptionButtons(false)` at the right, a painted glass card (`sidebarTop` to `sidebarBottom`, edge, radius 11) 20 from the sides that holds icon 72, headline (Display), message, options or progress and status; buttons below the card at the right, main one blue.
  Nothing moves behind the card, so no blur is needed. Progress 6 high, `accentBar` on `track`. Folder field like the search field, note with warning in `danger`. Focus ring `focusRing`, 2 wide, 2 outside, first Tab only shows it.
- `VERSION` = `2.0.0`, as the last step: it is compiled in everywhere, so everybody's next build is a full one. `THIRD-PARTY-NOTICES.txt`: a paragraph "Inter 4.001, Copyright 2020 The Inter Project Authors, SIL Open Font License 1.1, built into the three programs, unchanged, see OFL-Inter.txt". `package.ps1` already copies `licenses\*`.
- `release-checks.ps1`: `glass_tests` (no argument) and `bars_preview` (`--test`) join the tests; `setup_scripts.ps1` expects them.
- **Update from 1.0.0**, only in the test boxes of `setup_tests`, never on the real account: `an_update_from_1_0_0_brings_the_new_files` (file list of the 1.0.0 stage, then 2.0.0: `OFL-Inter.txt` there, nothing old left, choices and shortcuts kept, removal leaves nothing), `settings_of_1_0_0_are_read` (an ini written once by `build/v1/AtomPlayer.exe` in a
  `--data-dir`: volume, equalizer, place, automatic updates). Ini and file list lie as small files in `tests/data/v1`, so that the tests run in a clean copy. Never start the real 1.0.0 setup: it would work on the real account. That 1.0.0 refuses to replace 2.0.0 is the rule of `an_update_never_goes_back_a_version`
  and `newer_version_is_left_alone`: run both also with 2.0.0 installed and 1.0.0 offered. In the setups' resources and in "Apps" the version reads 2.0.0.
- **Parts that are there:** `PushButton` with `isDefault` for the main one (its shadow needs 16 around it), `CaptionButtons(false)`, `ProgressBar` (6 high), `drawGlows`. Inter is already built into both programs (+0.88 MB each).
- **Tests:** all of `setup_preview --test` with places from the widgets; new `the_card_holds_every_text` (longest reason, longest path, at 1, 1.5, 2, 3), `setup_has_inter_and_glows`.
- **Pictures** at 100, 150, 200 %: the 17 of today; the first page beside the mockup (glows, card, button).

## Task 8: main window
Answers for 2, 13, 22, 24 to 30, 47 to 49, 52, 59 (window titles stay) and 60 as a whole.
- **First, a real fault of 1.0.0:** `MainWindow` frees its `Impl` with the `VideoHost` in it before the base class destroys the window; `VideoHost::handle` then writes `hwnd_` into freed memory at `WM_NCDESTROY` (`video_host.cpp`). It happens when a `MainWindow` is destroyed while its window is open, as the checks do, so `window_preview --test` ends now and then with 0xC000041D.
  Tried in a throwaway copy: `~VideoHost() { if (hwnd_) DestroyWindow(hwnd_); }` gave no crash in 170 runs (one of them had 8 failed checks whose text is lost, 110 more were clean). `destroy()` in `~MainWindow` is wrong: it leaves a quit message behind and two checks fail.
- `window_checks.inl`: `doubleClickRow` and the click in `a_removed_file_does_not_open_the_video_view` count with rows of 24 and the old bars. Ask `places()`: `row0` is the first row, each next one `theme::row` lower.
- One window, `overChildren = true` and `transparent = true` (else its chain ignores alpha and the hole is black). Playlist view: base on, `LibraryView` over the whole client area, control bar in `footerSlot()` above it, picture under the hole. Video view: base off; ground, picture over the whole client area, layers `GlassTitle`, `GlassBar`, `MenuBar`, `Sign`. Sound file in the video view: base on with glows, note tile and title (Large), bars stay.
- **What the parts of group 2 need from the window** (`tests/bars_preview.cpp` and `tests/app_preview.cpp` do the same in small):
  - `CommandHost::popUp(avoid, items)` and `effectsOpen()` are to be overridden: until then the subtitles and sliders buttons of both views open nothing and the sliders are never lit. `trackMenuBeside` shows such a menu. When an effects panel opens or closes, also by Esc or its own button, call `refresh(0, …)` on the bar that is shown.
  - `LibraryView`: `captions()->onButton`, `isDragArea`, `setUpdate`, `setMaximized`, `setWindowActive`, `onMenu` with `wholeMenu` (it may get an empty RECT), `setPicture(…, true)` at `previewSlot()` after every layout and change (empty: no picture). `onPreviewClick` has to set `previewClicked = GetMessageTime()` as the click on the small picture does today, or the second half of a double click there switches to full screen.
  - `GlassTitle`: `setTitle`, `setUpdate`, `setActive`, `setMaximized`, `captions().onButton`, `onUpdate`, `onPlaylist`, `onMenu` with `wholeMenu`, `onScroll` to the bar's `onWheel`.
  - `MenuBar::setBounds` wants the left edge, the free width and `kHeight`: in the video view 10 below the glass title, in the playlist view at the toolbar's lower edge. The wheel over the menu row and a right click on bare glass (title, bar, menu row) are not handled by the layers: they come to the main window, which changes the volume and opens the whole menu, as over the picture.
  - `Sign`: `say(app.message())` at `kMessage`; `place(area, overVideo, menuRow)` at every layout and when the menu row comes or goes. In the playlist view the area is the sheet above the footer, in the video view the client area. Until this is done the player shows no messages.
  - The bar's branch for a floating bar lower than `theme::glassBar` (`ControlBar::Impl::arrange`) is there only for `hud.cpp` and goes with it. So does the footer ground that `MainWindow::onPaint` paints for the old window.
  - `theme::windowEdge`, mixed with `theme::window`, is the border of the window, as in the installer.
- **Change of view:** `showBase`, `setPicture` and the new places of the layers in one `Window::Batch`; new size to the engine at once; until its chain has it, the picture is scaled to its new place.
  **As built after the check:** never bent, the film in the old frame lies where the film belongs, black around it (`FilmPlace`). Our tree scales the old frame only. The first new one brings its own scale, the matrix of its swap chain (`SetMatrixTransform`), which changes with that Present; `PictureWatch` sets it in the moment between the engine's new buffers and the frame.
  While a film plays the engine looks for a new size only after a frame, one size each time: after two quick changes frames for the first one follow later, so the watch goes on until two frames in the last size have come.
  What may remain: one film frame in the wrong place if the engine shows it before the watch has seen the new buffers (not seen any more in the last measurements), and one or two refreshes at F without a film, where no curtain falls.
  To and from full screen a sheet with the film covers the monitor for two or three refreshes (`Curtain`), because the place of a window and its pixels reach the screen on two ways. **Resizing:** what `onLayout` does, `setPicture` too, is one Commit with the repaint; after it the size goes to the engine; never scaled, a black strip for a frame or two is right.
- `MainWindow` passes `App::start` the way and the size of the picture: `Composition`, or `Window` if `testSwitch("engine-window")`. With `Window`: `VideoHost` (disabled for the mouse, so all input comes to the main window) goes where the picture goes, `setGround(false)`, glass solid. `VideoView` takes click, double click, right click, wheel and pointer in both cases; `VideoHost` loses its callbacks. When `App::drawing()` becomes `Window` later (`kPictureChain`), the same is done then; after `setGround(false)` comes `setGround(true)` only if a chain is there again.
- `App::screenChanged()` at `WM_DISPLAYCHANGE` and when the window reaches another monitor. The size of the picture comes from `App::pictureSize()`, never from the chain itself.
- `main.cpp` reads `solid` and `bare` (`testSwitch`): `ui::forceGlass(false)` for the first, the word to `BarsLife` for the second. `prepareFonts()` as the first statement of a start with a window may win a little more; measure it.
- `CaptionButtons` has no tooltips yet, and the `WM_NC` mouse messages of the middle button have to be handed to `maximizeHover` and `maximizePress`.
- **The picture:** at `kPictureChain` the window calls `setPicture(app.pictureChain(), …)`, also when it is null, and commits in the same turn. `MainWindow::Impl::close()` calls `setPicture(nullptr, {})` and commits **before** `app.shutdown()`.
- **Arrow keys:** a skip now brings `kMessage` with every tap, which would leave the short path of `changed()` (`changes == kPosition`). It becomes `!(changes & ~(kPosition | kMessage))` and touches only the shown bar, the playing row and the sign: no layout, no title, no list. Task 3 has done so, but passes on only `kPosition` to the bar: `library->refresh(kPosition)` (while the playlist view is shown) and the sign have to be added **there**, or the playing row stands still and no message will ever show.
- **BarsLife** (`bars_life.*`, from `hud.*`; one timer, no poll): `struct Stay { bool paused, atEnd, sound, pointerOnBar, pointerOnPanel, menu, menuRow, dragging, filesOver; };` Bars show when a real move comes (a repeated position does not count) and while any of `Stay` is true. 2.5 s after the last move they go in 260 ms, and come in 140; the pointer hides with them, only over
  the picture and only while the program is in front. Both bars together. The same in the window and in full screen. Pausing brings them. `testSwitch("bare")`: never shown, all else works.
- **Frame:** `WindowFrame` keeps its rules. `HTMAXBUTTON` from `captions()` of the bar on show, or none while it is away. The upper 5 and the corners resize, except when maximised; then the close button also takes the edge and the corner. Empty parts of toolbar, sidebar head and glass title are caption (drag, double click, system menu). Restore icon while maximised.
- Not in front: captions and names in `textQuiet`, `rowOnInactive`; the search field loses the focus.
- Esc order, L, F, Alt, drop on every part of the window, second start, close within 1800 ms: as in 1.0.0. Bars are no step for Esc.
- `places` line in the log after every change of layout, only with `--log`: `places view=video scale=1.50 play=x,y,w,h …`, px of the client area, plus `bars shown=0|1` and `sign text=…`.
- Remove the old names from `theme.h`; no colour literal remains (`grep` for `rgb(0x` outside `theme.h`, `glass.h` and tests is empty but for the engine's black).
- **Tests:** every check of `window_checks.inl` keeps its meaning with places asked; new `bars_leave_and_come_back`, `bars_stay_while_paused`, `a_hidden_bar_takes_no_click`, `the_close_button_reaches_the_corner_when_maximised`, `the_maximise_button_offers_snap_layouts_in_both_views`, `the_view_changes_without_a_black_frame`,
  `the_engine_window_way_looks_and_works_the_same` (all input tests again), `energy_saver_while_playing_turns_the_glass_solid`, `arrow_keys_while_bars_fade`, `an_arrow_key_takes_the_short_path` (held key: no layout, no repaint of the list; the time of a turn on the UI thread is written down, without and with bars), `closing_lets_go_of_the_picture_first`, `the_base_is_given_back_in_the_video_view`.
- **Pictures** at 100, 150, 200 %: both windows of the mockup as whole windows, full screen with bars, menu, menu row, sound file, not in front, maximised, 480x320, `solid`, `engine-window`.

## Task 9: proof and package
- **Harness:** reads `places`; `BAR_HEIGHT` (its comment still names `theme::controlBarHeight`, which is gone), the class `mpv` and "front-most other window is the bar" go. `video_area()` cuts `picture`. `ATOM_TEST=bare` only where a test reads the picture itself (subtitles, turned and mirrored pictures, formats, the colour films of `test_playlist`). The row with the frame number lies at 5/9 to 6/9 of the picture's height, so in an upright picture neither bars nor sign cover it (by calculation from 480x320 to full screen). Arrow keys, window, sound, playlist, repeat, full screen and all measurements run with the controls, as the user has them. `works_while_the_list_has_focus` clicks the real first row (it hit the headings until now).
  `test_fullscreen.py` checks `bars shown` and that the picture of the bar's place changes and changes back.
- **Pictures of the screen:** a swap chain of 2.0 may carry a matrix, so its size says nothing about the size on the screen: read `picture` in the `places` line. In `harness.py` a right click posts no move before it: Windows answers a posted move with "the mouse has left", and the menu closes.
  A press on a button of the glass title counts only 150 ms after the bars came (`BarsLife::justCame`): a script that moves and presses at once has to wait. The 10 s buttons and the arrow keys are immediate.
- New `test_look.py`: the sign after one and three taps ("+10 s", "+30 s") with and without bars; bars leave after 2.5 s and stay while paused; menu button; repeat switch against R; `solid` and `engine-window`: arrow keys exact, skip, full screen. The whole suite runs twice: normal and `engine-window`.
- **Against 1.0.0** (`build/v1/AtomPlayer.exe`), same quiet PC, runs taken in turn, medians of at least 3 with the worst: start to window (27 ms), first picture (328 / 340), key to timeline (14), 1080p jump (264; paused, 31 taps 0.7 s apart, for the decoder's clock falls late, see the trap above), 4K near and exact (28 / 639), load at 1080p and 4K60 with and without controls, idle and paused, memory, 200 file changes, 1000 jumps, 4K60 for 60 s: lost and late pictures.
  Allowed: no more than 5 % or 5 ms slower, whichever is larger; exact 4K jump with controls +15 ms; window +5 ms wished, +10 ms at most (the font; the design wants the same start-up, so the number goes to the owner); not one lost picture more; memory +25 MB. Worse: find out why before writing it down. `docs/performance.md` gets the new table with 1.0.0 beside it.
- **Settings:** `build/v1/AtomPlayer.exe` and then 2.0 with the same `--data-dir`: volume, equalizer, place and switch are kept.
- **README:** "in the look of dark glass" instead of "dark grey and black, inspired by the look of VLC on the Mac"; the glass can be switched off in Windows (Settings, Personalisation, Colours, Transparency effects); Inter in the licence part; examples with 2.0.1. Pictures: the eight of `docs/screenshots` again with the same films, same names.
- **Formats:** `test_formats.py` in composition mode; the line about "the 1.0.0 installer" in `docs/formats.md` follows the result.
- **Mockup:** put own pictures beside `mockup-100/150/200.png`, go through them part by part, list every difference and why (known: rows 38, more controls, sign of forward right of the middle, darker glass over bright pictures).
- **Security again:** `test_security.py` with `build/hostile`, `player_security.inl` in both ways, `setup_security.inl`, no new import in the three programs (`dumpbin /imports` against `build/v1`), CFG, CET and `DEPENDENTLOADFLAG` still set, no traffic while playing.
- **`updater_tests` must be green before `package.ps1`:** `download_tries_again_after_a_failure` fails in whole runs on this PC since 2026-12-25, with the untouched 1.0.0 too, and passes alone. Very probably (seen in Defender's log, not proven by a counter-test) Defender takes the stub of the first checks (a copy of the test program, called `AtomPlayer-Setup-<next>.exe`) for `Trojan:Win32/Bearfoos.A!ml` and removes that
  path about 20 s later, when the harmless file of this check lies there. Never switch Defender off or add an exclusion, and do not dress the stub up so that Defender misses it: tell the owner, who can report the false alarm to Microsoft. Scan the 2.0 setup with current signatures before anybody gets it.
- **Skips without a sound device (repaired, 1.0.0 has the fault):** in a paused sound file the silent output reports up to 0.2 s of sound, times the speed, behind the place it has jumped to, and the next skip started from there. Now the place where an
  exact seek went stays the position until a report comes that cannot be explained by that (`SeekController::setPosition`, `App::Impl::lag`). Checks: `skips_in_a_paused_sound_file_add_up`, `seek_a_report_a_little_behind_does_not_move_a_landed_position`.
- **Pictures in tests, found in the last full runs:** subtitles stand half in the black bar below the film now, so `test_subtitles.py` looks at the whole area of the film; a single `capture()` of glass may show the blur of a window that is gone, so compare with `settled()`.
- Known since 1.0.0, not a fault of the look: a jump in the same instant as the choice of a sound track lands on the next key frame.
- Every state without anything over a paused picture (`ATOM_TEST=bare`; the sign alone was never measured): there 370 instead of 245 ms may come from the decoder's clock, see the trap above. Write down which states these are.
- `scripts/package.ps1 -AllTests`: two equal builds, `dist\AtomPlayer-Setup-2.0.0.exe` below 45 MB (1.0.0: 33.4 MB, expected about 2 MB more). `AtomPlayer-Setup-1.0.0.exe` in `dist` stays untouched. Nothing is signed, committed to `main`, pushed or published.

---

### Decisions where mockup, design and 1.0.0 disagree
| Question | Decision | Why |
|---|---|---|
| Sign "+10 s" left of the middle in the mockup | Forward right of the middle, back left, at the mockup's distance and height | The side says the direction |
| Position and length in the old message | Quieter, in the same sign | Bars are usually away when an arrow key is pressed |
| Remaining buttons without a place | Small icons outside the 10 s buttons; they leave first | At the mockup's own size its rows come out exactly |
| Alt in the playlist view | The menu row floats over the toolbar's lower edge, nothing moves | One behaviour in both views |
| Tooltips | Solid | Small, short-lived, always readable |
| Sidebar "glass" and installer card | Painted, no blur | Behind them lie only soft glows; blur would change nothing |
| Close at the left in panels | At the right | Mockup |
| Glass over bright films | Darker than in the mockup (picture at 64 % below the tint) | Else words and pills cannot be read over white |
| Way out: the design has owned windows with Windows' own backdrop | One tree above the engine's child window, solid glass; also on an HDR screen | One code for both ways; tell the owner that HDR users see no blur |
| Dropdown or submenu above another popup | Its glass shows the main window only | A popup's pixels are not copied |
| Left and Right in an open menu | Walk in the menu, as in 1.0.0 | Everywhere else they skip |

### Tests that must exist (names and values)
- Arrow keys: from 42.5 one tap 52.5, three taps 72.5 and "+30 s", held 2 s, during a fade, with the menu row lit, with a panel in front, in the search field, in both ways of drawing; the frame on screen is the exact one.
- Glass: solid within one second after each of the five conditions, back when it ends; readable over white, black and stripes.
- Life of the bars: gone 2.5 s ± 0.3 after the last move, back within 200 ms after a move, there while paused, no click on hidden ones.
- Places: 480x320, 680x500, 680x410, 960x620, 1920x1080, 3840x2160 at 1, 1.25, 1.5, 2 and 3: nothing overlaps, nothing is cut, everything is hit where it is drawn.
- Font: no file on disk, no installed font, other scripts complete, program starts without Inter.
- Update: 1.0.0 to 2.0.0 keeps settings and choices; 2.0.0 to 1.0.0 is refused.
- Idle < 0.1 % and paused < 0.2 % of a core, window < 250 ms, key to timeline median ≤ 50 ms, setup answers < 60 ms, closing < 900 ms: the limits of 1.0.0, unchanged.
