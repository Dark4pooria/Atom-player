// The playlist, opening files and what the engine reports. See app_playback.cpp, app_effects.cpp and app_updates.cpp for the rest.
#include "app/app.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <tuple>
#include <utility>

#include "app/app_impl.h"
#include "app/incoming_files.h"
#include "core/format.h"
#include "core/log.h"

namespace atom {
namespace {

constexpr double kSaveDelayMs = 3000, kEmptyFileMs = 50;
constexpr size_t kMaxSubtitles = 20;            // at once
constexpr int kLargePicture = 2'500'000;        // pixels; from here on it may take long to decode up to the exact frame

}  // namespace

std::wstring withSign(long value) { return (value > 0 ? L"+" : value < 0 ? L"\u2212" : L"") + std::to_wstring(std::abs(value)); }
std::string seconds(double value) { return std::format("{:.3f}", value); }

// ---- start and end -----------------------------------------------------------------------------------------------

App::Impl::Impl() : settings(loadSettings(settingsFile())), opener([this](PathOpener::Found found) { add(std::move(found)); }) {
    savedSettings = writeSettings(settings);
}

App::App() : impl_(std::make_unique<Impl>()) {}
App::~App() = default;

void App::start(HWND videoHost, HWND notifyWnd, UINT playerMsg, UINT updaterMsg, const std::wstring& testFeed, std::span<const PublicKey> testKeys,
                Drawing drawing, SIZE picture) {
    Impl& d = *impl_;
    d.opener.notify(notifyWnd, playerMsg);
    d.player->setPictureSize(picture);
    d.player->start(videoHost, notifyWnd, playerMsg, [&d](PlayerEvent event, const std::wstring& text) { d.handle(event, text); }, L"", drawing);
    d.player->setAudio(d.settings.audio);
    d.startUpdater(notifyWnd, updaterMsg, testFeed, testKeys);
}

void App::onPlayerMessage() {
    impl_->pumping = true;
    impl_->player->pump();
    impl_->pumping = false;
    impl_->opener.pump();
}

void App::onUpdaterMessage() { impl_->updater.pump(); }

void App::onTimer() {
    Impl& d = *impl_;
    const double now = log::nowMs();
    d.send(d.seeker.onTimer(now));
    if (d.saveAtMs && now >= *d.saveAtMs) d.saveSettings();
}

std::optional<double> App::nextTimerMs() const {
    const std::optional<double> seek = impl_->seeker.nextDeadline(), save = impl_->saveAtMs;
    return seek && save ? std::min(*seek, *save) : seek ? seek : save;
}

// There is little time, and the engine may hang: what matters comes first.
void App::shutdown() {
    Impl& d = *impl_;
    d.saveSettings();
    d.installWaitingUpdate();
    d.listeners.clear();
    if (!d.pumping) d.player = std::make_unique<Player>();          // Windows may say goodbye in the middle of its news
}

// ---- news --------------------------------------------------------------------------------------------------------

int App::subscribe(std::function<void(uint32_t)> listener) {
    impl_->listeners.emplace_back(++impl_->lastListener, std::move(listener));
    return impl_->lastListener;
}

void App::unsubscribe(int id) { std::erase_if(impl_->listeners, [id](const auto& l) { return l.first == id; }); }

void App::Impl::notify(uint32_t changes) {
    const auto all = listeners;                 // a listener may unsubscribe
    for (const auto& [id, call] : all) call(changes);
}

bool App::Impl::setMessage(Message::Kind kind, std::wstring text, std::wstring detail, int ms) {
    if (file == File::None) return false;
    message = {kind, std::move(text), std::move(detail), ms, message.serial + 1};
    return true;
}

void App::Impl::say(Message::Kind kind, std::wstring text, int ms) {
    if (setMessage(kind, std::move(text), {}, ms)) notify(kMessage);
}

void App::Impl::announce(const std::wstring& text) {
    notice = text;
    notify(kNotice);
}

void App::Impl::keepSettings() {
    if (!saveAtMs) saveAtMs = log::nowMs() + kSaveDelayMs;
}

void App::Impl::saveSettings() {
    saveAtMs.reset();
    std::string text = writeSettings(settings);
    if (text != savedSettings && atom::saveSettings(settingsFile(), settings)) savedSettings = std::move(text);
}

// ---- what the engine reports -------------------------------------------------------------------------------------

void App::Impl::handle(PlayerEvent event, const std::wstring& text) {
    if (event == PlayerEvent::Ready) return log::write("engine-ready");
    if (event == PlayerEvent::StartFailed) return engineFailed(text);
    if (event == PlayerEvent::StateChanged) return stateChanged();
    if (event == PlayerEvent::PictureChanged) return notify(kPictureChain);
    if (file == File::None) return;
    switch (event) {
    case PlayerEvent::FileLoaded: fileLoaded(); break;
    case PlayerEvent::FileFailed: fileFailed(text); break;
    case PlayerEvent::EndReached: ended(); break;
    case PlayerEvent::PlaybackRestart:
        log::write("restart", "pos=" + seconds(state().position));
        if (file == File::Opening) started();
        else send(seeker.onPlaybackRestart(log::nowMs()));
        break;
    case PlayerEvent::PositionChanged: moved(); break;
    case PlayerEvent::Message: say(Message::Kind::Warning, text, kWarnMs); break;
    default: break;
    }
}

void App::Impl::engineFailed(const std::wstring& reason) {
    log::write("engine-failed", "reason=" + toUtf8(reason));
    engineProblem = reason;
    stop();
    announce(reason);
}

void App::Impl::fileLoaded() {
    const MediaItem& item = playlist.at(playlist.current());
    log::write("loaded", std::format("duration={} file={}", seconds(state().duration), toUtf8(item.title)));
    playlist.setFailed(item.id, false);
    playlist.setDuration(item.id, state().duration);
    if (const auto files = subtitlesOf.find(item.id); files != subtitlesOf.end()) addSubtitles(files->second);
    seen = state();
    notify(kPlayback | kPlaylist | kTracks);
}

void App::Impl::fileFailed(const std::wstring& reason) {
    const MediaItem& item = playlist.at(playlist.current());
    log::write("failed", std::format("file={} reason={}", toUtf8(item.title), toUtf8(reason)));
    skipped = item.title;
    ++skippedCount;
    playlist.setFailed(item.id, true, reason);
    // Marked files are left out, so this comes to an end even when the whole list repeats.
    const std::optional<size_t> next = playlist.nextForUser();
    next ? play(*next, kPlaylist) : stop(kPlaylist);
}

void App::Impl::started() {
    file = File::Open;
    openedAtMs = log::nowMs();
    seeker.setPosition(state().position);
    if (state().videoWidth * state().videoHeight > kLargePicture) seeker.previewAlways();
    if (const int count = std::exchange(skippedCount, 0))
        say(Message::Kind::Warning, count == 1 ? L"Skipped " + skipped + L": it cannot be played" : L"Skipped " + std::to_wstring(count) + L" files that cannot be played", 3000);
    if (const double early = std::exchange(earlySkip, 0); early > 0) skip(early);
    notify(kPosition | kPlayback);
}

void App::Impl::ended() {
    log::write("end");
    if (paused || jumpedToEnd()) return notify(kPlayback | kPosition);
    if (seeker.pending()) return;               // on its way to somewhere else
    const bool empty = file == File::Opening || log::nowMs() - openedAtMs < kEmptyFileMs;
    emptyFiles = empty ? emptyFiles + 1 : 0;
    if (emptyFiles > playlist.size()) return stop();        // a whole round without anything to see or hear
    playOrStop(playlist.nextAfterEnd());
}

void App::Impl::moved() {
    seeker.setPosition(state().position, lag());
    if (const double now = log::nowMs(); log::enabled() && now - positionLoggedMs >= 1000) {
        positionLoggedMs = now;
        log::write("position", "pos=" + seconds(state().position));
    }
    notify(kPosition);
}

void App::Impl::stateChanged() {
    const auto playback = [](const PlayerState& s) {
        return std::tie(s.ready, s.loaded, s.paused, s.atEnd, s.hasVideo, s.duration, s.speed, s.videoWidth, s.videoHeight);
    };
    const PlayerState& now = state();
    uint32_t changes = playback(now) != playback(seen) ? kPlayback : 0;
    if (now.tracks != seen.tracks) {
        subtitle.reset();
        changes |= kTracks;
    }
    if (now.loaded && now.duration != seen.duration) {
        playlist.setDuration(currentId(), now.duration);
        changes |= kPlaylist;
    }
    seen = now;
    if (changes) notify(changes);
}

// ---- files -------------------------------------------------------------------------------------------------------

void App::Impl::addSubtitles(const std::vector<std::wstring>& paths) {
    for (const std::wstring& path : paths) {
        log::write("subtitle", "file=" + toUtf8(fileTitle(path)));
        player->addSubtitle(path);
        say(Message::Kind::Track, L"Subtitles: " + displayName(fileTitle(path)));
    }
}

void App::openPaths(const std::vector<std::wstring>& paths, Open how, size_t before) {
    Impl& d = *impl_;
    if (paths.empty()) return;
    std::vector<std::wstring> allowed = openablePaths(paths);
    if (allowed.empty()) return d.announce(L"Only files on this PC or in shared folders can be opened.");
    if (how == Open::PlayNow && d.file == Impl::File::None) d.earlySkip = 0;                // meant for an earlier choice
    d.opener.open(std::move(allowed), how == Open::PlayNow, before < d.playlist.size() ? d.playlist.at(before).id : 0);
    if (d.opener.playWaits()) d.notify(kPlayback);          // no longer stopped
}

void App::Impl::add(PathOpener::Found found) {
    std::vector<std::wstring>& subtitles = found.files.subtitles;
    if (subtitles.size() > kMaxSubtitles) subtitles.resize(kMaxSubtitles);
    const size_t first = playlist.add(found.files.media, found.before ? playlist.indexOf(found.before) : Playlist::npos);
    if (first == Playlist::npos) {
        if (state().loaded) addSubtitles(subtitles);
        else if (file == File::Opening) std::ranges::move(subtitles, std::back_inserter(subtitlesOf[currentId()]));
        if (stopped()) earlySkip = 0;
        notify(kPlayback);
        if (found.play && subtitles.empty()) announce(L"There is no video or sound file that Atom Player could open.");
        return;
    }
    if (!subtitles.empty()) subtitlesOf[playlist.at(first).id] = std::move(subtitles);
    log::write("playlist", std::format("count={}", playlist.size()));
    if (!found.play) return notify(kPlaylist);
    const double early = file == File::None ? earlySkip : 0;
    choose(first, kPlaylist);
    if (early > 0) skip(early);
}

void App::playIndex(size_t index) {
    if (index < impl_->playlist.size()) impl_->choose(index);
}

void App::Impl::choose(size_t index, uint32_t alsoChanged) {
    opener.dropPlay();
    skippedCount = 0;
    emptyFiles = 0;
    play(index, alsoChanged);
}

void App::Impl::play(size_t index, uint32_t alsoChanged) {
    if (!engineProblem.empty()) {
        stop(alsoChanged);
        return announce(engineProblem);
    }
    resetFile();
    file = File::Opening;
    playlist.setCurrent(index);
    const MediaItem& item = playlist.at(index);
    log::write("play-index", std::format("index={}", index));
    log::write("load", "file=" + toUtf8(item.title));
    player->load(item.path);
    notify(kPlayback | kPosition | kCurrent | kLoop | kEffects | kTracks | alsoChanged);
}

void App::Impl::stop(uint32_t alsoChanged) {
    const bool active = file != File::None;
    resetFile();
    file = File::None;
    playlist.setCurrent(Playlist::npos);
    if (active) player->stop();
    if (active || alsoChanged) notify(kPlayback | kPosition | kCurrent | kLoop | kEffects | kTracks | alsoChanged);
}

void App::Impl::playOrStop(std::optional<size_t> index) { index ? play(*index) : stop(); }

// After the last try every file may be marked as failed. Play is worth another round.
void App::Impl::startPlaylist() {
    if (playlist.empty()) return;
    if (!playlist.first())
        for (size_t i = 0; i < playlist.size(); ++i) playlist.setFailed(playlist.at(i).id, false);
    choose(*playlist.first(), kPlaylist);
}

// The same as the engine does by itself for every new file.
void App::Impl::resetFile() {
    seeker.reset();
    loop.clear();
    effects = {.picture = effects.picture, .subtitleScale = effects.subtitleScale};
    paused = false;
    speed = 1;
    earlySkip = 0;
    burst = {};
    subtitle.reset();
    lastJump.reset();
    saidUnskippable = false;
}

void App::removeItems(std::vector<size_t> indices) {
    Impl& d = *impl_;
    const size_t before = d.playlist.size();
    const Playlist::RemoveResult removed = d.playlist.remove(std::move(indices));
    if (d.playlist.size() == before) return;
    std::erase_if(d.subtitlesOf, [&d](const auto& entry) { return d.playlist.indexOf(entry.first) == Playlist::npos; });
    log::write("playlist", std::format("count={}", d.playlist.size()));
    if (!removed.currentRemoved) return d.notify(kPlaylist);
    for (size_t i = removed.replacement; i < d.playlist.size(); ++i)
        if (!d.playlist.at(i).failed) return d.choose(i, kPlaylist);
    d.stop(kPlaylist);
}

void App::moveItems(std::vector<size_t> indices, size_t before) {
    impl_->playlist.move(std::move(indices), before);
    impl_->notify(kPlaylist);
}

void App::clearPlaylist() {
    Impl& d = *impl_;
    d.playlist.clear();
    d.subtitlesOf.clear();
    log::write("playlist", "count=0");
    d.stop(kPlaylist);
}

void App::stop() {
    impl_->opener.dropPlay();
    impl_->stop(kPlayback);
}

void App::next() {
    if (const auto index = impl_->playlist.nextForUser()) impl_->choose(*index);
}

void App::cycleRepeat() { setRepeat(Playlist::nextMode(impl_->playlist.repeat())); }

void App::setRepeat(RepeatMode mode) {
    Impl& d = *impl_;
    struct Name { const char* log; const wchar_t* text; };
    const Name name = mode == RepeatMode::One ? Name{"one", L"this file"} : mode == RepeatMode::All ? Name{"all", L"whole playlist"} : Name{"off", L"off"};
    if (d.playlist.repeat() == RepeatMode::One) d.forgetRepeatedJump();
    d.playlist.setRepeat(mode);
    d.player->setLoopFile(mode == RepeatMode::One);         // without a gap; an A-B section comes first
    log::write("repeat", std::string("mode=") + name.log);
    d.say(Message::Kind::Repeat, std::wstring(L"Repeat: ") + name.text);
    d.notify(kRepeat);
}

// ---- read side ---------------------------------------------------------------------------------------------------

const PlayerState& App::player() const { return impl_->state(); }
const Playlist& App::playlist() const { return impl_->playlist; }
const AbLoop& App::loop() const { return impl_->loop; }
const AudioSettings& App::audio() const { return impl_->settings.audio; }
bool App::muted() const { return impl_->muted; }
const VideoEffects& App::effects() const { return impl_->effects; }
const std::wstring& App::notice() const { return impl_->notice; }
const Message& App::message() const { return impl_->message; }
Drawing App::drawing() const { return impl_->player->drawing(); }
IDXGISwapChain* App::pictureChain() const { return impl_->player->picture(); }
SIZE App::pictureSize() const { return impl_->player->pictureSize(); }
void App::setPictureSize(SIZE px) { impl_->player->setPictureSize(px); }
void App::screenChanged() { impl_->player->screenChanged(); }
Settings& App::settings() { return impl_->settings; }
Updater& App::updater() { return impl_->updater; }
const Settings& App::settings() const { return impl_->settings; }
const Updater& App::updater() const { return impl_->updater; }

double App::displayPosition() const {
    const Impl& d = *impl_;
    if (d.file == Impl::File::Open) return d.seeker.displayPosition();
    const double duration = d.file == Impl::File::Opening ? d.state().duration : -1;
    return duration < 0 ? d.earlySkip : std::min(d.earlySkip, duration);
}

bool App::stopped() const { return impl_->stopped(); }

std::wstring App::title() const {
    const size_t current = impl_->playlist.current();
    return current == Playlist::npos ? L"Atom Player" : impl_->playlist.at(current).title;
}

}  // namespace atom
