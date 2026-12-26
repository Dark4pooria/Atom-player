// A pretend App with its menus and keys: it lists, "plays" and reports like the real one, but opens no file and makes
// no sound. For working on the windows without the engine. Files with "broken" in their name fail to open.
#include <algorithm>
#include <cmath>
#include <format>
#include "app/app.h"
#include "app/commands.h"
#include "app/incoming_files.h"
#include "core/format.h"
#include "core/media_types.h"
#include "fake_app.h"

namespace atom {
namespace {

constexpr int kTickMs = 100;

double pretendDuration(const std::wstring& title) {   // the same for the same name, 3 to 110 minutes
    return 180.4 + static_cast<double>(std::hash<std::wstring>{}(title) % 6400);
}

bool soundOnly(const std::wstring& title) {
    const std::wstring ext = title.substr(std::min(title.rfind(L'.'), title.size()));
    return ext == L".mp3" || ext == L".flac" || ext == L".m4a" || ext == L".wav";
}

std::vector<Track> pretendTracks(bool video) {
    std::vector<Track> tracks;
    if (video) tracks.push_back({1, TrackType::Video, L"1920 \u00D7 1080 (H.264)", true});
    tracks.push_back({1, TrackType::Audio, L"English (AAC 5.1)", true});
    if (!video) return tracks;
    tracks.push_back({2, TrackType::Audio, L"Commentary (AAC stereo)"});
    tracks.push_back({1, TrackType::Subtitle, L"English", true});
    tracks.push_back({2, TrackType::Subtitle, L"Deutsch"});
    return tracks;
}

}  // namespace

struct App::Impl {
    PlayerState state;
    Playlist playlist;
    AbLoop loop;
    VideoEffects effects;
    Settings settings;
    Updater updater;
    std::wstring notice;
    Message message;
    double skipped = 0, skippedAt = 0;          // the sum of quick taps
    bool muted = false;
    std::vector<std::pair<int, std::function<void(uint32_t)>>> listeners;
    int lastListener = 0;
    HWND window = nullptr;
    UINT news = 0;
    UINT_PTR timer = 0;
    inline static Impl* ticking = nullptr;      // thread timers carry no data

    ~Impl() { if (timer) KillTimer(nullptr, timer); }

    void notify(uint32_t changes) {
        const bool run = state.loaded && !state.paused && !state.atEnd;
        if (run && !timer) {
            ticking = this;
            timer = SetTimer(nullptr, 0, kTickMs, [](HWND, UINT, UINT_PTR, DWORD) { ticking->tick(); });
        } else if (!run && timer) {
            KillTimer(nullptr, std::exchange(timer, 0));
        }
        const auto all = listeners;             // a listener may unsubscribe
        for (const auto& [id, call] : all) call(changes);
    }

    void tick() {
        state.position += kTickMs / 1000.0 * state.speed;
        if (loop.active() && state.position >= *loop.b()) state.position = *loop.a();
        if (state.position < state.duration) return notify(kPosition);
        play(playlist.nextAfterEnd());
    }

    void unload() {
        const bool ready = state.ready;
        state = {};
        state.ready = ready;
        loop.clear();
        effects = {.picture = effects.picture, .subtitleScale = effects.subtitleScale};
    }

    void play(std::optional<size_t> index) {    // skips files that fail, as the real one does
        unload();
        while (index) {
            const MediaItem item = playlist.at(*index);
            playlist.setCurrent(*index);
            const bool broken = item.title.find(L"broken") != std::wstring::npos;
            playlist.setFailed(item.id, broken);
            if (!broken) {
                state.loaded = true;
                state.hasVideo = !soundOnly(item.title);
                state.duration = pretendDuration(item.title);
                state.seekable = !item.title.ends_with(L".h264");      // a bare stream of pictures, as the engine says
                state.mediaTitle = item.title;
                state.tracks = pretendTracks(state.hasVideo);
                if (state.hasVideo) state.videoWidth = 1920, state.videoHeight = 1080;
                playlist.setDuration(item.id, state.duration);
                break;
            }
            index = playlist.nextAfterEnd();
        }
        if (!state.loaded) playlist.setCurrent(Playlist::npos);
        notify(kAll);
    }

    void say(Message::Kind kind, std::wstring text, std::wstring detail = {}) {
        if (!state.loaded) return;
        message = {.kind = kind, .text = std::move(text), .detail = std::move(detail), .serial = message.serial + 1};
        notify(kMessage);
    }

    uint32_t place(double seconds) {            // the changes
        const bool section = loop.active(), wasAtEnd = state.atEnd;
        state.position = std::clamp(seconds, section ? *loop.a() : 0.0, section ? *loop.b() : state.duration);
        state.atEnd = state.position >= state.duration;
        return state.atEnd == wasAtEnd ? kPosition : kPosition | kPlayback;
    }
    void moveTo(double seconds) { notify(place(seconds)); }

    void drawPicture() {
        if (fakeEngine.step) {
            if (fakeEngine.steps.empty()) return;
            fakeEngine.size = fakeEngine.steps.front();
            fakeEngine.steps.erase(fakeEngine.steps.begin());
            fakeEngine.onSize(fakeEngine.size);
            return;
        }
        const bool here = fakeEngine.onSize && fakeEngine.drawing == Drawing::Composition;
        fakeEngine.chain = here ? fakeEngine.onSize(fakeEngine.asked) : nullptr;
        fakeEngine.size = fakeEngine.chain ? fakeEngine.asked : SIZE{};
        if (!fakeEngine.chain) fakeEngine.drawing = Drawing::Window;
    }
};

App::App() : impl_(std::make_unique<Impl>()) {}
App::~App() = default;
void App::start(HWND, HWND notify, UINT playerNews, UINT, const std::wstring&, std::span<const PublicKey>, Drawing drawing, SIZE size) {
    impl_->window = notify;
    impl_->news = playerNews;
    fakeEngine.drawing = fakeEngine.onSize ? drawing : Drawing::Window;
    fakeEngine.asked = size;
    impl_->drawPicture();
    impl_->state.ready = true;
    impl_->notify(kAll);
}
void App::onPlayerMessage() {                           // the picture has its new size, or has gone
    impl_->drawPicture();
    impl_->notify(kPictureChain);
}
void App::onUpdaterMessage() {}
void App::onTimer() {}
std::optional<double> App::nextTimerMs() const { return std::nullopt; }
void App::shutdown() {
    if (fakeEngine.onEnd) fakeEngine.onEnd();
    fakeEngine.chain = nullptr;
    impl_->unload();
    impl_->notify(0);
}

int App::subscribe(std::function<void(uint32_t)> listener) {
    impl_->listeners.emplace_back(++impl_->lastListener, std::move(listener));
    return impl_->lastListener;
}
void App::unsubscribe(int id) { std::erase_if(impl_->listeners, [id](const auto& l) { return l.first == id; }); }

// ---- files -----------------------------------------------------------------------------------------------------

void App::openPaths(const std::vector<std::wstring>& paths, Open how, size_t before) {
    if (paths.empty()) return;
    const std::vector<std::wstring> allowed = openablePaths(paths);                 // as the real one
    if (allowed.empty()) {
        impl_->notice = L"Only files on this PC or in shared folders can be opened.";
        return impl_->notify(kNotice);
    }
    const ExpandedPaths files = expandPaths(allowed);
    if (impl_->state.loaded) for (const std::wstring& subtitle : files.subtitles) addSubtitle(subtitle);
    const size_t first = impl_->playlist.add(files.media, before);
    if (first == Playlist::npos) return;
    if (how == Open::PlayNow) impl_->play(first);
    else impl_->notify(kPlaylist);
}
void App::playIndex(size_t index) { if (index < impl_->playlist.size()) impl_->play(index); }
void App::removeItems(std::vector<size_t> indices) {
    const Playlist::RemoveResult removed = impl_->playlist.remove(std::move(indices));
    if (!removed.currentRemoved) return impl_->notify(kPlaylist);
    impl_->play(removed.replacement == Playlist::npos ? std::nullopt : std::optional(removed.replacement));
}
void App::moveItems(std::vector<size_t> indices, size_t before) { impl_->playlist.move(std::move(indices), before); impl_->notify(kPlaylist); }
void App::clearPlaylist() { impl_->playlist.clear(); impl_->play(std::nullopt); }

// ---- playback --------------------------------------------------------------------------------------------------

void App::togglePlay() {
    if (!impl_->state.loaded) return impl_->play(impl_->playlist.first());
    if (impl_->state.atEnd) return impl_->play(impl_->playlist.nextAfterEnd());
    impl_->state.paused = !impl_->state.paused;
    impl_->notify(kPlayback);
}
void App::stop() { impl_->play(std::nullopt); }
void App::next() { if (const auto i = impl_->playlist.nextForUser()) impl_->play(i); }
void App::previous() {
    const auto i = impl_->playlist.previousForUser();
    if (impl_->state.loaded && (impl_->state.position > 3 || !i)) return impl_->moveTo(0);
    if (i) impl_->play(i);
}
void App::skip(double seconds) {
    if (!impl_->state.loaded) return;
    const double now = static_cast<double>(GetTickCount64());
    if (now - impl_->skippedAt > impl_->message.ms || impl_->skipped * seconds < 0) impl_->skipped = 0;
    impl_->skipped += seconds;
    impl_->skippedAt = now;
    const uint32_t changes = impl_->place(impl_->state.position + seconds);
    using Kind = Message::Kind;
    const Kind kind = impl_->state.position <= 0 ? Kind::Start : impl_->state.atEnd ? Kind::End : impl_->skipped < 0 ? Kind::Back : Kind::Forward;
    impl_->message = {.kind = kind,
                      .text = kind == Kind::Start ? L"Start" : kind == Kind::End ? L"End" : std::format(L"{}{:g} s", impl_->skipped < 0 ? L'\u2212' : L'+', std::abs(impl_->skipped)),
                      .detail = formatTime(impl_->state.position) + L" / " + formatTime(impl_->state.duration), .serial = impl_->message.serial + 1};
    impl_->notify(changes | kMessage);                  // in one, as the real one
}
void App::seekFraction(double fraction, bool) { if (impl_->state.loaded) impl_->moveTo(fraction * impl_->state.duration); }
void App::frameStep(bool forward) {
    if (!impl_->state.loaded) return;
    impl_->state.paused = true;
    impl_->moveTo(impl_->state.position + (forward ? 0.04 : -0.04));
}
void App::changeSpeed(int direction) { setSpeed(std::round((impl_->state.speed + direction * 0.1) * 10) / 10); }
void App::setSpeed(double speed) {
    impl_->state.speed = std::clamp(speed, 0.25, 4.0);
    impl_->notify(kPlayback);
    impl_->say(Message::Kind::Speed, std::format(L"Speed {:g}\u00D7", impl_->state.speed));
}
void App::cycleRepeat() { setRepeat(Playlist::nextMode(impl_->playlist.repeat())); }
void App::setRepeat(RepeatMode mode) {
    impl_->playlist.setRepeat(mode);
    impl_->notify(kRepeat);
    impl_->say(Message::Kind::Repeat, mode == RepeatMode::Off ? L"Repeat: off" : mode == RepeatMode::One ? L"Repeat: this file" : L"Repeat: whole playlist");
}
void App::pressAb() {
    if (!impl_->state.loaded || !impl_->loop.press(impl_->state.position)) return;
    impl_->notify(kLoop);
    const std::wstring a = impl_->loop.a() ? formatTime(*impl_->loop.a()) : L"";
    impl_->say(Message::Kind::Loop, impl_->loop.active() ? L"A-B repeat: " + a + L" \u2013 " + formatTime(*impl_->loop.b()) : impl_->loop.a() ? L"A-B repeat from " + a : L"A-B repeat: off");
}
void App::clearAb() {
    impl_->loop.clear();
    impl_->notify(kLoop);
    impl_->say(Message::Kind::Loop, L"A-B repeat: off");
}
void App::dragMarker(bool isA, double fraction) {
    const double at = fraction * impl_->state.duration;
    isA ? impl_->loop.dragA(at, impl_->state.duration) : impl_->loop.dragB(at, impl_->state.duration);
    impl_->notify(kLoop);
}

// ---- sound, picture, subtitles ---------------------------------------------------------------------------------

void App::setVolume(int percent) {
    impl_->settings.audio.volume = std::clamp(percent, 0, kMaxVolume);
    impl_->muted = false;
    impl_->notify(kVolume);
}
void App::changeVolume(int delta) {
    setVolume(impl_->settings.audio.volume + delta);
    impl_->say(Message::Kind::Volume, std::format(L"Volume {} %", impl_->settings.audio.volume));
}
void App::toggleMute() {
    impl_->muted = !impl_->muted;
    impl_->notify(kVolume);
    if (impl_->muted) impl_->say(Message::Kind::Muted, L"Sound off");
    else impl_->say(Message::Kind::Volume, std::format(L"Volume {} %", impl_->settings.audio.volume));
}
void App::setAudio(const AudioSettings& audio) { impl_->settings.audio = audio; impl_->notify(kVolume | kEffects); }

void App::setEffects(const VideoEffects& effects) { impl_->effects = effects; impl_->notify(kEffects); }
void App::rotateBy(int degrees) { impl_->effects.rotation = ((impl_->effects.rotation + degrees) % 360 + 360) % 360; impl_->notify(kEffects); }
void App::resetPicture() { impl_->effects.picture = {}; impl_->notify(kEffects); }
void App::resetGeometry() {
    impl_->effects = {.picture = impl_->effects.picture, .subtitleDelay = impl_->effects.subtitleDelay, .subtitleScale = impl_->effects.subtitleScale};
    impl_->notify(kEffects);
}
void App::addSubtitle(const std::wstring& path) {
    if (!impl_->state.loaded) return;
    const auto isSubtitle = [](const Track& t) { return t.type == TrackType::Subtitle; };
    const int id = 1 + static_cast<int>(std::ranges::count_if(impl_->state.tracks, isSubtitle));
    impl_->state.tracks.push_back({id, TrackType::Subtitle, fileTitle(path), false, true});
    selectTrack(TrackType::Subtitle, id);
}
void App::selectTrack(TrackType type, int id) {
    std::wstring name = L"off";
    for (Track& t : impl_->state.tracks) if (t.type == type && (t.selected = t.id == id)) name = t.label;
    impl_->notify(kTracks);
    impl_->say(Message::Kind::Track, (type == TrackType::Subtitle ? L"Subtitles: " : L"Audio: ") + name);
}
void App::cycleSubtitle() {
    int count = 0, selected = 0;
    for (const Track& t : impl_->state.tracks) if (t.type == TrackType::Subtitle) { ++count; if (t.selected) selected = t.id; }
    selectTrack(TrackType::Subtitle, (selected + 1) % (count + 1));
}
void App::nudgeSubtitle(double seconds) { impl_->effects.subtitleDelay += seconds; impl_->notify(kEffects); }

// ---- read side -------------------------------------------------------------------------------------------------

const PlayerState& App::player() const { return impl_->state; }
const Playlist& App::playlist() const { return impl_->playlist; }
const AbLoop& App::loop() const { return impl_->loop; }
const AudioSettings& App::audio() const { return impl_->settings.audio; }
bool App::muted() const { return impl_->muted; }
const VideoEffects& App::effects() const { return impl_->effects; }
double App::displayPosition() const { return impl_->state.position; }
bool App::stopped() const { return !impl_->state.loaded; }
std::wstring App::title() const {
    const size_t i = impl_->playlist.current();
    return i == Playlist::npos ? L"Atom Player" : impl_->playlist.at(i).title;
}
const std::wstring& App::notice() const { return impl_->notice; }
const Message& App::message() const { return impl_->message; }
Drawing App::drawing() const { return fakeEngine.drawing; }
IDXGISwapChain* App::pictureChain() const { return fakeEngine.chain; }
SIZE App::pictureSize() const { return fakeEngine.size; }
void App::setPictureSize(SIZE size) {
    if (size.cx == fakeEngine.asked.cx && size.cy == fakeEngine.asked.cy) return;
    fakeEngine.asked = size;
    if (fakeEngine.step) return fakeEngine.steps.push_back(size);
    if (fakeEngine.chain) PostMessageW(impl_->window, impl_->news, 0, 0);     // the engine needs a moment, too
}
void App::screenChanged() { ++fakeEngine.screenChanges; }
Settings& App::settings() { return impl_->settings; }
Updater& App::updater() { return impl_->updater; }
const Settings& App::settings() const { return impl_->settings; }
const Updater& App::updater() const { return impl_->updater; }
void App::setAutoUpdate(bool on) { impl_->settings.autoUpdate = on; impl_->notify(kUpdates); }

// ---- menus and keys --------------------------------------------------------------------------------------------

namespace {

ui::MenuItem item(Cmd cmd, const wchar_t* text, const wchar_t* shortcut = L"", bool enabled = true, bool checked = false) {
    return {.id = static_cast<int>(cmd), .text = text, .shortcut = shortcut, .enabled = enabled, .checked = checked};
}

ui::MenuItem trackMenu(const App& app, TrackType type, const wchar_t* title) {
    ui::MenuItem menu{.text = title};
    const int first = static_cast<int>(type == TrackType::Audio ? Cmd::AudioTrackFirst : Cmd::SubtitleTrackFirst);
    bool any = false;
    for (const Track& t : app.player().tracks) {
        if (t.type != type) continue;
        any |= t.selected;
        menu.children.push_back({.id = first + t.id, .text = t.label, .checked = t.selected});
    }
    menu.enabled = !menu.children.empty();
    if (type == TrackType::Subtitle && menu.enabled) menu.children.insert(menu.children.begin(), {.id = first, .text = L"Off", .checked = !any});
    return menu;
}

}  // namespace

std::vector<MenuGroup> buildMenus(const App& app, bool fullscreen, bool libraryShown) {
    const bool loaded = !app.stopped(), video = loaded && app.player().hasVideo, list = !app.playlist().empty();
    const RepeatMode repeat = app.playlist().repeat();
    const VideoEffects& fx = app.effects();
    const auto line = ui::MenuItem::line;
    const auto aspect = [&](Cmd cmd, const wchar_t* text, const char* value) { return item(cmd, text, L"", video, fx.aspect == value); };
    return {
        {L"File", {item(Cmd::OpenFiles, L"Open files\u2026", L"Ctrl+O"), item(Cmd::OpenFolder, L"Open folder\u2026", L"Ctrl+Shift+O"), line(),
                   item(Cmd::Exit, L"Exit", L"Alt+F4")}},
        {L"Playback", {item(Cmd::PlayPause, loaded && !app.player().paused ? L"Pause" : L"Play", L"Space", list), item(Cmd::Stop, L"Stop", L"S", loaded), line(),
                       item(Cmd::Previous, L"Previous", L"P", list), item(Cmd::Next, L"Next", L"N", list), line(),
                       item(Cmd::SkipBack10, L"Back 10 seconds", L"Left", loaded), item(Cmd::SkipForward10, L"Forward 10 seconds", L"Right", loaded), line(),
                       {.text = L"Repeat", .children = {item(Cmd::RepeatOff, L"Off", L"", true, repeat == RepeatMode::Off), item(Cmd::RepeatOne, L"This file", L"", true, repeat == RepeatMode::One),
                                                        item(Cmd::RepeatAll, L"Whole playlist", L"", true, repeat == RepeatMode::All)}},
                       item(Cmd::AbPress, L"A-B repeat", L"B", loaded, app.loop().active()), line(),
                       item(Cmd::SpeedUp, L"Faster", L"]", loaded), item(Cmd::SpeedDown, L"Slower", L"[", loaded), item(Cmd::SpeedNormal, L"Normal speed", L"", loaded)}},
        {L"Audio", {item(Cmd::VolumeUp, L"Volume up", L"Up"), item(Cmd::VolumeDown, L"Volume down", L"Down"), item(Cmd::Mute, L"Mute", L"M", true, app.muted()), line(),
                    trackMenu(app, TrackType::Audio, L"Audio track"), line(), item(Cmd::AudioEffects, L"Audio effects\u2026", L"Ctrl+Shift+E")}},
        {L"Video", {item(Cmd::FullscreenToggle, L"Full screen", L"F", video, fullscreen), line(),
                    item(Cmd::RotateRight, L"Rotate right", L"Ctrl+R", video), item(Cmd::RotateLeft, L"Rotate left", L"", video),
                    item(Cmd::MirrorH, L"Mirror horizontally", L"", video, fx.mirrorH), item(Cmd::MirrorV, L"Mirror vertically", L"", video, fx.mirrorV),
                    {.text = L"Aspect ratio", .enabled = video, .children = {aspect(Cmd::AspectDefault, L"Default", ""), aspect(Cmd::Aspect16x9, L"16:9", "16:9"),
                                                                             aspect(Cmd::Aspect4x3, L"4:3", "4:3"), aspect(Cmd::Aspect235, L"2.35:1", "2.35:1"), aspect(Cmd::Aspect1x1, L"1:1", "1:1")}},
                    item(Cmd::GeometryReset, L"Reset rotation and crop", L"", video), line(), item(Cmd::VideoEffects, L"Video effects\u2026", L"Ctrl+E")}},
        {L"Subtitles", {item(Cmd::AddSubtitle, L"Add subtitle file\u2026", L"Ctrl+U", loaded), trackMenu(app, TrackType::Subtitle, L"Subtitle track"), line(),
                        item(Cmd::SubtitleEarlier, L"Earlier", L"G", video), item(Cmd::SubtitleLater, L"Later", L"H", video)}},
        {L"View", {item(Cmd::LibraryToggle, L"Playlist", L"L", loaded, libraryShown), item(Cmd::Search, L"Search", L"Ctrl+F")}},
        {L"Help", {item(Cmd::CheckForUpdates, L"Check for updates\u2026"), item(Cmd::ChooseDefaultApps, L"Choose default apps\u2026"), line(), item(Cmd::About, L"About Atom Player")}},
    };
}

std::vector<ui::MenuItem> wholeMenu(const App& app, bool fullscreen, bool libraryShown) {
    std::vector<ui::MenuItem> all;
    for (MenuGroup& group : buildMenus(app, fullscreen, libraryShown)) all.push_back({.text = std::move(group.title), .children = std::move(group.items)});
    return all;
}

std::vector<ui::MenuItem> subtitleMenu(const App& app) {
    std::vector<ui::MenuItem> menu = trackMenu(app, TrackType::Subtitle, L"").children;
    if (menu.empty()) menu.push_back(item(Cmd::SubtitleTrackFirst, L"Off", L"", false, true));
    menu.push_back(ui::MenuItem::line());
    menu.push_back(item(Cmd::AddSubtitle, L"Add subtitle file\u2026", L"Ctrl+U", !app.stopped() && app.player().hasVideo));
    return menu;
}

std::vector<ui::MenuItem> effectsMenu() {
    return {item(Cmd::VideoEffects, L"Video effects\u2026", L"Ctrl+E"), item(Cmd::AudioEffects, L"Audio effects\u2026", L"Ctrl+Shift+E")};
}

std::optional<Cmd> commandForKey(WPARAM vk, bool ctrl, bool shift, bool alt) {
    struct Key { WPARAM vk; Cmd cmd; bool ctrl = false, shift = false, alt = false; };
    static constexpr Key keys[] = {
        {VK_LEFT, Cmd::SkipBack10}, {VK_RIGHT, Cmd::SkipForward10}, {VK_LEFT, Cmd::SkipBack60, true}, {VK_RIGHT, Cmd::SkipForward60, true},
        {VK_UP, Cmd::VolumeUp}, {VK_DOWN, Cmd::VolumeDown}, {VK_SPACE, Cmd::PlayPause}, {'F', Cmd::FullscreenToggle}, {VK_F11, Cmd::FullscreenToggle},
        {VK_RETURN, Cmd::FullscreenToggle, false, false, true}, {VK_ESCAPE, Cmd::Escape}, {'M', Cmd::Mute}, {'N', Cmd::Next}, {'P', Cmd::Previous}, {'S', Cmd::Stop},
        {'R', Cmd::RepeatCycle}, {'B', Cmd::AbPress}, {'L', Cmd::LibraryToggle}, {'V', Cmd::SubtitleNext}, {'G', Cmd::SubtitleEarlier}, {'H', Cmd::SubtitleLater},
        {VK_OEM_4, Cmd::SpeedDown}, {VK_OEM_6, Cmd::SpeedUp}, {VK_OEM_PERIOD, Cmd::FrameForward}, {VK_OEM_COMMA, Cmd::FrameBack},
        {'O', Cmd::OpenFiles, true}, {'O', Cmd::OpenFolder, true, true}, {'U', Cmd::AddSubtitle, true}, {'E', Cmd::VideoEffects, true}, {'E', Cmd::AudioEffects, true, true},
        {'R', Cmd::RotateRight, true}, {'F', Cmd::Search, true}, {VK_MEDIA_PLAY_PAUSE, Cmd::PlayPause}, {VK_MEDIA_STOP, Cmd::Stop},
        {VK_MEDIA_NEXT_TRACK, Cmd::Next}, {VK_MEDIA_PREV_TRACK, Cmd::Previous},
    };
    for (const Key& k : keys) if (k.vk == vk && k.ctrl == ctrl && k.shift == shift && k.alt == alt) return k.cmd;
    return std::nullopt;
}

void runCommand(Cmd cmd, App& app, CommandHost& host) {
    const auto change = [&app](auto&& edit) {
        VideoEffects fx = app.effects();
        edit(fx);
        app.setEffects(fx);
    };
    const auto aspect = [&](const char* ratio) { change([ratio](VideoEffects& fx) { fx.aspect = ratio; }); };
    switch (cmd) {
    case Cmd::OpenFiles: case Cmd::OpenFolder:   // no dialog here
        return app.openPaths({L"C:\\Videos\\Harbour at dawn.mkv", L"C:\\Videos\\A broken download.avi", L"C:\\Videos\\Family dinner.mp4"}, App::Open::PlayNow);
    case Cmd::AddSubtitle: return app.addSubtitle(L"C:\\Videos\\Harbour at dawn.en.srt");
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
    case Cmd::VolumeUp: return app.changeVolume(5);
    case Cmd::VolumeDown: return app.changeVolume(-5);
    case Cmd::Mute: return app.toggleMute();
    case Cmd::AudioEffects: return host.toggleAudioEffects();
    case Cmd::RotateRight: return app.rotateBy(90);
    case Cmd::RotateLeft: return app.rotateBy(-90);
    case Cmd::Rotate180: return app.rotateBy(180);
    case Cmd::MirrorH: return change([](VideoEffects& fx) { fx.mirrorH = !fx.mirrorH; });
    case Cmd::MirrorV: return change([](VideoEffects& fx) { fx.mirrorV = !fx.mirrorV; });
    case Cmd::GeometryReset: return app.resetGeometry();
    case Cmd::VideoEffects: return host.toggleVideoEffects();
    case Cmd::AspectDefault: return aspect("");
    case Cmd::Aspect16x9: return aspect("16:9");
    case Cmd::Aspect4x3: return aspect("4:3");
    case Cmd::Aspect235: return aspect("2.35:1");
    case Cmd::Aspect1x1: return aspect("1:1");
    case Cmd::SubtitleNext: return app.cycleSubtitle();
    case Cmd::SubtitleEarlier: return app.nudgeSubtitle(-0.05);
    case Cmd::SubtitleLater: return app.nudgeSubtitle(0.05);
    case Cmd::FullscreenToggle: return host.toggleFullscreen();
    case Cmd::LibraryToggle: return host.toggleLibrary();
    case Cmd::Search: return host.focusSearch();
    case Cmd::Escape: return host.escape();
    case Cmd::About: return host.showAbout();
    default: break;
    }
    const int id = static_cast<int>(cmd), audio = static_cast<int>(Cmd::AudioTrackFirst), subtitle = static_cast<int>(Cmd::SubtitleTrackFirst);
    if (id >= subtitle) app.selectTrack(TrackType::Subtitle, id - subtitle);
    else if (id >= audio) app.selectTrack(TrackType::Audio, id - audio);
}

}  // namespace atom
