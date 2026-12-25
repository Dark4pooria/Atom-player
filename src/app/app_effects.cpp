// Sound, picture and subtitles.
#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "app/app_impl.h"
#include "core/format.h"
#include "core/log.h"

namespace atom {
namespace {

constexpr double kMaxSubtitleDelay = 600;       // seconds

template <class Settings, class Value>
struct Part { const wchar_t* name; Value Settings::*value; };

constexpr Part<PictureSettings, int> kPicture[] = {
    {L"Brightness", &PictureSettings::brightness}, {L"Contrast", &PictureSettings::contrast}, {L"Saturation", &PictureSettings::saturation},
    {L"Gamma", &PictureSettings::gamma}, {L"Hue", &PictureSettings::hue}};
constexpr Part<CropSettings, double> kCrop[] = {
    {L"Crop left", &CropSettings::left}, {L"Crop top", &CropSettings::top}, {L"Crop right", &CropSettings::right}, {L"Crop bottom", &CropSettings::bottom}};

std::wstring pictureText(const PictureSettings& from, const PictureSettings& to) {
    for (const auto& part : kPicture) if (from.*part.value != to.*part.value) return std::wstring(part.name) + L" " + withSign(to.*part.value);
    return {};
}

std::wstring cropText(const CropSettings& from, const CropSettings& to) {
    for (const auto& part : kCrop) if (from.*part.value != to.*part.value) return std::format(L"{} {} %", part.name, std::lround(to.*part.value * 100));
    return {};
}

std::wstring mirrorText(const VideoEffects& fx) {
    return fx.mirrorH && fx.mirrorV ? L"Mirrored both ways" : fx.mirrorH ? L"Mirrored horizontally" : fx.mirrorV ? L"Mirrored vertically" : L"Not mirrored";
}

}  // namespace

// ---- sound -------------------------------------------------------------------------------------------------------

void App::setVolume(int percent) {
    AudioSettings audio = impl_->settings.audio;
    audio.volume = percent;
    if (impl_->muted) toggleMute();
    setAudio(audio);
}

void App::changeVolume(int delta) {
    setVolume(impl_->settings.audio.volume + delta);
    impl_->say(Message::Kind::Volume, std::format(L"Volume {} %", impl_->settings.audio.volume));
}

void App::setAudio(const AudioSettings& wanted) {
    Impl& d = *impl_;
    AudioSettings audio = wanted;
    audio.volume = std::clamp(audio.volume, 0, kMaxVolume);
    const bool louder = audio.volume != d.settings.audio.volume;
    if (audio == d.settings.audio) return;
    d.settings.audio = audio;
    d.player->setAudio(audio);
    d.keepSettings();
    if (louder) d.logVolume();
    d.notify(kVolume | kEffects);
}

void App::toggleMute() {
    Impl& d = *impl_;
    d.muted = !d.muted;
    d.player->setMuted(d.muted);
    d.logVolume();
    if (d.muted) d.say(Message::Kind::Muted, L"Sound off");
    else d.say(Message::Kind::Volume, std::format(L"Volume {} %", d.settings.audio.volume));
    d.notify(kVolume);
}

void App::Impl::logVolume() const { log::write("volume", std::format("value={} muted={}", settings.audio.volume, muted ? 1 : 0)); }

// ---- picture -----------------------------------------------------------------------------------------------------

void App::setEffects(const VideoEffects& wanted) {
    Impl& d = *impl_;
    const VideoEffects old = std::exchange(d.effects, wanted), &now = d.effects;
    if (d.file == Impl::File::None) d.effects = {.picture = wanted.picture, .subtitleScale = wanted.subtitleScale};
    if (now.picture != old.picture) {
        d.player->setPicture(now.picture);
        d.say(Message::Kind::Picture, now.picture == PictureSettings{} ? L"Picture: original" : pictureText(old.picture, now.picture));
    }
    if (now.rotation != old.rotation) {
        d.player->setRotation(now.rotation);
        log::write("rotate", std::format("degrees={}", now.rotation));
        d.say(Message::Kind::Picture, std::format(L"Rotation {}\u00B0", now.rotation));
    }
    if (now.mirrorH != old.mirrorH || now.mirrorV != old.mirrorV) {
        d.player->setMirror(now.mirrorH, now.mirrorV);
        log::write("mirror", std::format("h={} v={}", now.mirrorH ? 1 : 0, now.mirrorV ? 1 : 0));
        d.say(Message::Kind::Picture, mirrorText(now));
    }
    if (now.crop != old.crop) {
        d.player->setCrop(now.crop);
        log::write("crop", std::format("left={:g} top={:g} right={:g} bottom={:g}", now.crop.left, now.crop.top, now.crop.right, now.crop.bottom));
        d.say(Message::Kind::Picture, now.crop == CropSettings{} ? L"Not cropped" : cropText(old.crop, now.crop));
    }
    if (now.aspect != old.aspect) {
        d.player->setAspect(now.aspect);
        d.say(Message::Kind::Picture, L"Aspect ratio: " + (now.aspect.empty() ? L"original" : fromUtf8(now.aspect)));
    }
    if (now.subtitleDelay != old.subtitleDelay) {
        d.player->setSubtitleDelay(now.subtitleDelay);
        log::write("subtitle", "delay=" + seconds(now.subtitleDelay));
        d.say(Message::Kind::Track, L"Subtitle timing " + withSign(std::lround(now.subtitleDelay * 1000)) + L" ms");
    }
    if (now.subtitleScale != old.subtitleScale) {
        d.player->setSubtitleScale(now.subtitleScale);
        d.say(Message::Kind::Track, std::format(L"Subtitle size {} %", std::lround(now.subtitleScale * 100)));
    }
    d.notify(kEffects);
}

void App::rotateBy(int degrees) {
    VideoEffects fx = impl_->effects;
    fx.rotation = ((fx.rotation + degrees) % 360 + 360) % 360;
    setEffects(fx);
}

void App::resetPicture() {
    VideoEffects fx = impl_->effects;
    fx.picture = {};
    setEffects(fx);
}

void App::resetGeometry() {
    const VideoEffects& fx = impl_->effects;
    setEffects({.picture = fx.picture, .subtitleDelay = fx.subtitleDelay, .subtitleScale = fx.subtitleScale});
}

// ---- subtitles and tracks ----------------------------------------------------------------------------------------

void App::addSubtitle(const std::wstring& path) { openPaths({path}, Open::Append); }

void App::addSubtitles(uint32_t video, const std::vector<std::wstring>& paths) {
    Impl& d = *impl_;
    const bool playing = d.playlist.current() != Playlist::npos && d.currentId() == video;
    if (playing || paths.empty()) openPaths(paths, Open::Append);
    else d.announce(L"The subtitles were not added, because their video is no longer playing.");
}

void App::selectTrack(TrackType type, int id) {
    Impl& d = *impl_;
    const std::vector<Track>& tracks = d.state().tracks;
    const auto track = std::ranges::find_if(tracks, [&](const Track& t) { return t.type == type && t.id == id; });
    if (id != 0 && track == tracks.end()) return;
    d.player->selectTrack(type, id);
    if (type == TrackType::Subtitle) {
        d.subtitle = id;
        log::write("subtitle", std::format("id={}", id));
    }
    d.say(Message::Kind::Track, (type == TrackType::Subtitle ? L"Subtitles: " : type == TrackType::Audio ? L"Audio: " : L"Video: ") + (id ? track->label : L"off"));
}

void App::cycleSubtitle() {
    Impl& d = *impl_;
    std::vector<int> ids;
    int selected = 0;
    for (const Track& t : d.state().tracks) {
        if (t.type != TrackType::Subtitle) continue;
        ids.push_back(t.id);
        if (t.selected) selected = t.id;
    }
    if (ids.empty()) return d.say(Message::Kind::Track, L"No subtitles");
    ids.push_back(0);
    const auto current = std::ranges::find(ids, d.subtitle.value_or(selected));
    selectTrack(TrackType::Subtitle, current == ids.end() || current + 1 == ids.end() ? ids.front() : *(current + 1));
}

void App::nudgeSubtitle(double change) {
    VideoEffects fx = impl_->effects;
    fx.subtitleDelay = std::clamp(std::round((fx.subtitleDelay + change) * 1000) / 1000, -kMaxSubtitleDelay, kMaxSubtitleDelay);
    setEffects(fx);
}

}  // namespace atom
