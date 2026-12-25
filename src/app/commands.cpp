#include "app/commands.h"

#include <shellapi.h>

#include <algorithm>

#include "app/file_dialogs.h"
#include "core/format.h"

namespace atom {
namespace {

using ui::MenuItem;

constexpr int kAudioTracks = static_cast<int>(Cmd::AudioTrackFirst), kSubtitleTracks = static_cast<int>(Cmd::SubtitleTrackFirst);
constexpr int kTrackIds = kSubtitleTracks - kAudioTracks;
constexpr int kVolumeStep = 5;
constexpr double kTimingStep = 0.05, kSizeStep = 0.1, kSmallest = 0.5, kLargest = 2.5;

// ---- menus -------------------------------------------------------------------------------------------------------

MenuItem item(Cmd cmd, std::wstring text, const wchar_t* shortcut = L"", bool enabled = true, bool checked = false) {
    return {.id = static_cast<int>(cmd), .text = std::move(text), .shortcut = shortcut, .enabled = enabled, .checked = checked};
}

MenuItem submenu(const wchar_t* text, std::vector<MenuItem> children, bool enabled = true) {
    return {.text = text, .enabled = enabled, .children = std::move(children)};
}

std::vector<MenuItem> trackItems(const App& app, TrackType type) {         // "Off" first, nothing without tracks
    const int first = type == TrackType::Audio ? kAudioTracks : kSubtitleTracks;
    std::vector<MenuItem> tracks;
    bool any = false;
    for (const Track& t : app.player().tracks) {
        if (t.type != type || t.id <= 0 || t.id >= kTrackIds) continue;      // the numbers come from the file
        any |= t.selected;
        tracks.push_back({.id = first + t.id, .text = t.label, .checked = t.selected});
    }
    if (!tracks.empty()) tracks.insert(tracks.begin(), {.id = first, .text = L"Off", .checked = !any});
    return tracks;
}

MenuItem trackMenu(const App& app, TrackType type, const wchar_t* text) {
    std::vector<MenuItem> tracks = trackItems(app, type);
    const bool enabled = !tracks.empty();
    return submenu(text, std::move(tracks), enabled);
}

MenuItem addSubtitleItem(bool video) { return item(Cmd::AddSubtitle, L"Add subtitle file\u2026", L"Ctrl+U", video); }
MenuItem videoEffectsItem() { return item(Cmd::VideoEffects, L"Video effects\u2026", L"Ctrl+E"); }
MenuItem audioEffectsItem() { return item(Cmd::AudioEffects, L"Audio effects\u2026", L"Ctrl+Shift+E"); }

MenuItem repeatMenu(RepeatMode mode) {
    return submenu(L"Repeat", {item(Cmd::RepeatOff, L"Off", L"", true, mode == RepeatMode::Off), item(Cmd::RepeatOne, L"This file", L"", true, mode == RepeatMode::One),
                               item(Cmd::RepeatAll, L"Whole playlist", L"", true, mode == RepeatMode::All), MenuItem::line(), item(Cmd::RepeatCycle, L"Next mode", L"R")});
}

MenuItem aspectMenu(const std::string& now, bool enabled) {
    const auto choice = [&](Cmd cmd, const wchar_t* text, const char* value) { return item(cmd, text, L"", true, now == value); };
    return submenu(L"Aspect ratio", {choice(Cmd::AspectDefault, L"Default", ""), choice(Cmd::Aspect16x9, L"16:9", "16:9"), choice(Cmd::Aspect4x3, L"4:3", "4:3"),
                                     choice(Cmd::Aspect235, L"2.35:1", "2.35:1"), choice(Cmd::Aspect1x1, L"1:1", "1:1")}, enabled);
}

MenuItem updateItem(const UpdateStatus& status) {
    using Stage = UpdateStatus::Stage;
    const std::wstring version = L"Atom Player " + fromUtf8(status.newVersion);
    switch (status.stage) {
    case Stage::Ready: return item(Cmd::InstallUpdate, L"Restart into " + version);
    case Stage::Available: return item(Cmd::InstallUpdate, L"Download " + version);
    case Stage::Downloading: return item(Cmd::None, L"Downloading " + version, L"", false);
    case Stage::Checking: return item(Cmd::None, L"Checking for updates", L"", false);
    default: return item(Cmd::CheckForUpdates, L"Check for updates");
    }
}

// ---- actions -----------------------------------------------------------------------------------------------------

// The only two addresses that Atom Player ever hands to Windows.
void openAddress(HWND owner, Cmd cmd) {
    const bool website = cmd == Cmd::OpenWebsite;
    SHELLEXECUTEINFOW open{sizeof open};
    open.fMask = SEE_MASK_ASYNCOK;
    open.hwnd = owner;
    open.lpFile = website ? L"https://github.com/Dark4pooria/Atom-player" : L"ms-settings:defaultapps?registeredAppUser=Atom%20Player";
    open.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&open);
}

void addSubtitles(App& app, CommandHost& host) {
    if (!app.player().hasVideo || app.playlist().current() == Playlist::npos) return;
    const MediaItem video = app.playlist().at(app.playlist().current());                    // another one may play when the dialog closes
    app.addSubtitles(video.id, chooseSubtitles(host.dialogOwner(), video.path));
}

template <class Edit> void change(App& app, Edit edit) {
    VideoEffects fx = app.effects();
    edit(fx);
    app.setEffects(fx);
}

void setAspect(App& app, const char* ratio) { change(app, [ratio](VideoEffects& fx) { fx.aspect = ratio; }); }

void resizeSubtitles(App& app, double step) {
    change(app, [step](VideoEffects& fx) { fx.subtitleScale = std::clamp(fx.subtitleScale + step, kSmallest, kLargest); });
}

void selectTrack(App& app, int id) {
    if (id >= kSubtitleTracks) app.selectTrack(TrackType::Subtitle, id - kSubtitleTracks);
    else if (id >= kAudioTracks) app.selectTrack(TrackType::Audio, id - kAudioTracks);
}

}  // namespace

std::vector<MenuGroup> buildMenus(const App& app, bool fullscreen, bool libraryShown) {
    const bool open = !app.stopped(), video = open && app.player().hasVideo, list = !app.playlist().empty();
    const bool running = open && !app.player().paused && !app.player().atEnd;
    const AbLoop::Stage stage = app.loop().stage();
    const VideoEffects& fx = app.effects();
    const MenuItem line = MenuItem::line();
    return {
        {L"File", {item(Cmd::OpenFiles, L"Open files\u2026", L"Ctrl+O"), item(Cmd::OpenFolder, L"Open folder\u2026", L"Ctrl+Shift+O"), line,
                   item(Cmd::Exit, L"Exit", L"Alt+F4")}},
        {L"Playback", {item(Cmd::PlayPause, running ? L"Pause" : L"Play", L"Space", open || list), item(Cmd::Stop, L"Stop", L"S", open), line,
                       item(Cmd::Previous, L"Previous", L"P", list), item(Cmd::Next, L"Next", L"N", list), line,
                       item(Cmd::SkipBack10, L"Back 10 seconds", L"Left", open), item(Cmd::SkipForward10, L"Forward 10 seconds", L"Right", open),
                       item(Cmd::SkipBack60, L"Back 1 minute", L"Ctrl+Left", open), item(Cmd::SkipForward60, L"Forward 1 minute", L"Ctrl+Right", open),
                       item(Cmd::FrameBack, L"Back 1 frame", L",", video), item(Cmd::FrameForward, L"Forward 1 frame", L".", video), line,
                       repeatMenu(app.playlist().repeat()),
                       item(Cmd::AbPress, stage == AbLoop::Stage::Off ? L"Start A-B repeat here" : stage == AbLoop::Stage::ASet ? L"End A-B repeat here" : L"A-B repeat", L"B",
                            open, stage == AbLoop::Stage::Active),
                       item(Cmd::AbClear, L"Clear A-B repeat", L"", stage != AbLoop::Stage::Off), line,
                       item(Cmd::SpeedUp, L"Faster", L"]", open), item(Cmd::SpeedDown, L"Slower", L"[", open), item(Cmd::SpeedNormal, L"Normal speed", L"", open)}},
        {L"Audio", {item(Cmd::VolumeUp, L"Volume up", L"Up"), item(Cmd::VolumeDown, L"Volume down", L"Down"), item(Cmd::Mute, L"Mute", L"M", true, app.muted()), line,
                    trackMenu(app, TrackType::Audio, L"Audio track"), line, audioEffectsItem()}},
        {L"Video", {item(Cmd::FullscreenToggle, L"Full screen", L"F", open, fullscreen), line,
                    item(Cmd::RotateRight, L"Rotate right", L"Ctrl+R", video), item(Cmd::RotateLeft, L"Rotate left", L"", video), item(Cmd::Rotate180, L"Turn upside down", L"", video),
                    item(Cmd::MirrorH, L"Mirror horizontally", L"", video, fx.mirrorH), item(Cmd::MirrorV, L"Mirror vertically", L"", video, fx.mirrorV),
                    aspectMenu(fx.aspect, video), item(Cmd::GeometryReset, L"Reset rotation and crop", L"", video), line, videoEffectsItem()}},
        {L"Subtitles", {addSubtitleItem(video), trackMenu(app, TrackType::Subtitle, L"Subtitle track"),
                        item(Cmd::SubtitleNext, L"Next track", L"V", video), line,
                        item(Cmd::SubtitleEarlier, L"Earlier", L"G", video), item(Cmd::SubtitleLater, L"Later", L"H", video), line,
                        item(Cmd::SubtitleLarger, L"Larger", L"", video), item(Cmd::SubtitleSmaller, L"Smaller", L"", video)}},
        {L"View", {item(Cmd::LibraryToggle, L"Playlist", L"L", open, libraryShown), item(Cmd::Search, L"Search", L"Ctrl+F")}},
        {L"Help", {item(Cmd::AutoUpdate, L"Update Atom Player automatically", L"", true, app.settings().autoUpdate), updateItem(app.updater().status()), line,
                   item(Cmd::ChooseDefaultApps, L"Choose default apps\u2026"), item(Cmd::OpenWebsite, L"Project page"), line, item(Cmd::About, L"About Atom Player")}},
    };
}

std::vector<MenuItem> wholeMenu(const App& app, bool fullscreen, bool libraryShown) {
    std::vector<MenuItem> all;
    for (MenuGroup& group : buildMenus(app, fullscreen, libraryShown)) all.push_back({.text = std::move(group.title), .children = std::move(group.items)});
    return all;
}

std::vector<MenuItem> subtitleMenu(const App& app) {
    std::vector<MenuItem> menu = trackItems(app, TrackType::Subtitle);
    if (menu.empty()) menu.push_back(item(Cmd::SubtitleTrackFirst, L"Off", L"", false, true));
    menu.push_back(MenuItem::line());
    menu.push_back(addSubtitleItem(!app.stopped() && app.player().hasVideo));
    return menu;
}

std::vector<MenuItem> effectsMenu() { return {videoEffectsItem(), audioEffectsItem()}; }

std::optional<Cmd> commandForKey(WPARAM vk, bool ctrl, bool shift, bool alt) {
    struct Key { WPARAM vk; Cmd cmd; bool ctrl = false, shift = false, alt = false; };
    static constexpr Key kKeys[] = {
        {VK_LEFT, Cmd::SkipBack10}, {VK_RIGHT, Cmd::SkipForward10}, {VK_LEFT, Cmd::SkipBack60, true}, {VK_RIGHT, Cmd::SkipForward60, true},
        {VK_UP, Cmd::VolumeUp}, {VK_DOWN, Cmd::VolumeDown}, {VK_SPACE, Cmd::PlayPause}, {'F', Cmd::FullscreenToggle}, {VK_F11, Cmd::FullscreenToggle},
        {VK_RETURN, Cmd::FullscreenToggle, false, false, true}, {VK_ESCAPE, Cmd::Escape}, {'M', Cmd::Mute}, {'N', Cmd::Next}, {'P', Cmd::Previous}, {'S', Cmd::Stop},
        {'R', Cmd::RepeatCycle}, {'B', Cmd::AbPress}, {'L', Cmd::LibraryToggle}, {'V', Cmd::SubtitleNext}, {'G', Cmd::SubtitleEarlier}, {'H', Cmd::SubtitleLater},
        {VK_OEM_4, Cmd::SpeedDown}, {VK_OEM_6, Cmd::SpeedUp}, {VK_OEM_PERIOD, Cmd::FrameForward}, {VK_OEM_COMMA, Cmd::FrameBack},
        {'O', Cmd::OpenFiles, true}, {'O', Cmd::OpenFolder, true, true}, {'U', Cmd::AddSubtitle, true}, {'E', Cmd::VideoEffects, true}, {'E', Cmd::AudioEffects, true, true},
        {'R', Cmd::RotateRight, true}, {'F', Cmd::Search, true}, {VK_MEDIA_PLAY_PAUSE, Cmd::PlayPause}, {VK_MEDIA_STOP, Cmd::Stop},
        {VK_MEDIA_NEXT_TRACK, Cmd::Next}, {VK_MEDIA_PREV_TRACK, Cmd::Previous},
    };
    for (const Key& k : kKeys) if (k.vk == vk && k.ctrl == ctrl && k.shift == shift && k.alt == alt) return k.cmd;
    return std::nullopt;
}

void runCommand(Cmd cmd, App& app, CommandHost& host) {
    switch (cmd) {
    case Cmd::None: return;
    case Cmd::OpenFiles: return app.openPaths(chooseMedia(host.dialogOwner()), App::Open::PlayNow);
    case Cmd::OpenFolder: return app.openPaths(chooseFolder(host.dialogOwner()), App::Open::PlayNow);
    case Cmd::AddSubtitle: return addSubtitles(app, host);
    case Cmd::Exit: return host.quit();
    case Cmd::PlayPause: return app.togglePlay();
    case Cmd::Stop: return app.stop();
    case Cmd::Next: return app.next();
    case Cmd::Previous: return app.previous();
    case Cmd::SkipBack10: return app.skip(-10);
    case Cmd::SkipForward10: return app.skip(10);
    case Cmd::SkipBack60: return app.skip(-60);
    case Cmd::SkipForward60: return app.skip(60);
    case Cmd::FrameBack: return app.frameStep(false);
    case Cmd::FrameForward: return app.frameStep(true);
    case Cmd::SpeedDown: return app.changeSpeed(-1);
    case Cmd::SpeedUp: return app.changeSpeed(1);
    case Cmd::SpeedNormal: return app.setSpeed(1);
    case Cmd::RepeatCycle: return app.cycleRepeat();
    case Cmd::RepeatOff: return app.setRepeat(RepeatMode::Off);
    case Cmd::RepeatOne: return app.setRepeat(RepeatMode::One);
    case Cmd::RepeatAll: return app.setRepeat(RepeatMode::All);
    case Cmd::AbPress: return app.pressAb();
    case Cmd::AbClear: return app.clearAb();
    case Cmd::VolumeUp: return app.changeVolume(kVolumeStep);
    case Cmd::VolumeDown: return app.changeVolume(-kVolumeStep);
    case Cmd::Mute: return app.toggleMute();
    case Cmd::AudioEffects: return host.toggleAudioEffects();
    case Cmd::RotateRight: return app.rotateBy(90);
    case Cmd::RotateLeft: return app.rotateBy(-90);
    case Cmd::Rotate180: return app.rotateBy(180);
    case Cmd::MirrorH: return change(app, [](VideoEffects& fx) { fx.mirrorH = !fx.mirrorH; });
    case Cmd::MirrorV: return change(app, [](VideoEffects& fx) { fx.mirrorV = !fx.mirrorV; });
    case Cmd::GeometryReset: return app.resetGeometry();
    case Cmd::VideoEffects: return host.toggleVideoEffects();
    case Cmd::AspectDefault: return setAspect(app, "");
    case Cmd::Aspect16x9: return setAspect(app, "16:9");
    case Cmd::Aspect4x3: return setAspect(app, "4:3");
    case Cmd::Aspect235: return setAspect(app, "2.35:1");
    case Cmd::Aspect1x1: return setAspect(app, "1:1");
    case Cmd::SubtitleNext: return app.cycleSubtitle();
    case Cmd::SubtitleEarlier: return app.nudgeSubtitle(-kTimingStep);
    case Cmd::SubtitleLater: return app.nudgeSubtitle(kTimingStep);
    case Cmd::SubtitleLarger: return resizeSubtitles(app, kSizeStep);
    case Cmd::SubtitleSmaller: return resizeSubtitles(app, -kSizeStep);
    case Cmd::FullscreenToggle: return host.toggleFullscreen();
    case Cmd::LibraryToggle: return host.toggleLibrary();
    case Cmd::Search: return host.focusSearch();
    case Cmd::Escape: return host.escape();
    case Cmd::AutoUpdate: return app.setAutoUpdate(!app.settings().autoUpdate);
    case Cmd::CheckForUpdates: return app.updater().checkNow();
    case Cmd::InstallUpdate: return app.installUpdate() ? host.quit() : void();
    case Cmd::ChooseDefaultApps: case Cmd::OpenWebsite: return openAddress(host.dialogOwner(), cmd);
    case Cmd::About: return host.showAbout();
    default: return selectTrack(app, static_cast<int>(cmd));
    }
}

}  // namespace atom
