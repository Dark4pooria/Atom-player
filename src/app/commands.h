// One list of commands for the menu bar, the menus of the buttons, the context menu and the keyboard.
#pragma once
#include <optional>
#include <vector>
#include "app/app.h"
#include "ui/menu.h"

namespace atom {

enum class Cmd : int {
    None, OpenFiles, OpenFolder, AddSubtitle, Exit,
    PlayPause, Stop, Next, Previous, SkipBack10, SkipForward10, SkipBack60, SkipForward60, FrameBack, FrameForward,
    SpeedDown, SpeedUp, SpeedNormal, RepeatCycle, RepeatOff, RepeatOne, RepeatAll, AbPress, AbClear,
    VolumeUp, VolumeDown, Mute, AudioEffects,
    RotateRight, RotateLeft, Rotate180, MirrorH, MirrorV, GeometryReset, VideoEffects,
    AspectDefault, Aspect16x9, Aspect4x3, Aspect235, Aspect1x1,
    SubtitleNext, SubtitleEarlier, SubtitleLater, SubtitleLarger, SubtitleSmaller,
    FullscreenToggle, LibraryToggle, Search, Escape,
    AutoUpdate, CheckForUpdates, InstallUpdate, ChooseDefaultApps, About, OpenWebsite,
    AudioTrackFirst = 1000, SubtitleTrackFirst = 2000,   // + track id; SubtitleTrackFirst + 0 = off
};

struct MenuGroup { std::wstring title; std::vector<ui::MenuItem> items; };
std::vector<MenuGroup> buildMenus(const App&, bool fullscreen, bool libraryShown);   // File, Playback, Audio, Video, Subtitles, View, Help
std::vector<ui::MenuItem> wholeMenu(const App&, bool fullscreen, bool libraryShown);  // the same seven as submenus: menu button and right click
std::vector<ui::MenuItem> subtitleMenu(const App&);                                  // of the subtitles button
std::vector<ui::MenuItem> effectsMenu();                                             // of the sliders button
std::optional<Cmd> commandForKey(WPARAM vk, bool ctrl, bool shift, bool alt);        // see "Keyboard" in the design

// What commands need from the window.
struct CommandHost {
    virtual ~CommandHost() = default;
    virtual HWND dialogOwner() = 0;
    virtual void toggleFullscreen() = 0;  virtual void toggleLibrary() = 0;  virtual void focusSearch() = 0;  virtual void escape() = 0;
    virtual void toggleVideoEffects() = 0;  virtual void toggleAudioEffects() = 0;  virtual void showAbout() = 0;  virtual void quit() = 0;
    virtual bool effectsOpen() const { return false; }                                      // one of the two panels: the sliders button is lit
    virtual int popUp(RECT /*avoid*/, const std::vector<ui::MenuItem>&) { return 0; }       // beside this part of the screen; the chosen id or 0
};
void runCommand(Cmd, App&, CommandHost&);

}  // namespace atom
