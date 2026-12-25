#include "engine/player.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <deque>
#include <map>
#include <span>
#include <thread>
#include <utility>

#include "core/format.h"
#include "core/log.h"
#include "engine/engine.h"
#include "engine/engine_options.h"
#include "engine/media_path.h"
#include "engine/mpv_api.h"
#include "engine/picture_geometry.h"
#include "engine/screen.h"
#include "engine/subtitle_queue.h"
#include "engine/track_label.h"

namespace atom {

namespace {

using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
using Command = std::vector<std::string>;

constexpr DWORD kShutdownMs = 1000;                             // it takes 0.06 s, or for ever when a hostile file keeps the engine busy
constexpr auto kAudioRest = std::chrono::milliseconds(300);     // a slider that rested this long has been let go
constexpr size_t kMaxTracks = 500;                              // hostile files may claim any number

// If neither the graphics card nor the software decoder can open a damaged video, the engine tries both for ever and never
// answers again. So every file is opened twice: the picture alone with the software decoder, which takes a few milliseconds,
// and then for playing. Changing the decoder of an open file instead may lose its first key frame, and the picture stands still.
constexpr const char* kPictureTest = "hwdec=no,aid=no,sid=no";
constexpr const char* kSoftwareOnly = "hwdec=no";
constexpr const char* kHardwareAllowed = "hwdec=auto-safe";

// MPEG transport and program streams (TV recordings, camcorders, discs) do not list their key frames. The engine starts reading
// between two of them, and the first picture is that of the next one, up to many seconds too late, or none if there is no other.
// So it has to start earlier. In MP4 files with VVC the key frame may belong behind the target, too.
constexpr double kLead = 3;             // seconds; enough for nearly all recordings
constexpr double kLongLead = 12;        // if the right picture did not come all the same
constexpr double kOffTarget = 0.1;
bool isRecording(std::string_view format) { return format == "mpegts" || format == "mpeg"; }
// In an AVI file that has lost its index, every picture may pass for a key frame.
bool mayMiss(std::string_view format) { return isRecording(format) || format == "avi"; }
// Pictures without times, as some cameras write them. The engine would end such a file at the first jump.
bool hasTimes(std::string_view format) { return format != "h264" && format != "hevc" && format != "vvc" && format != "mjpeg"; }

constexpr const wchar_t* kPathRefused = L"Only files on this PC or in shared folders can be opened";
constexpr const wchar_t* kSubtitleUnreadable = L"This subtitle file cannot be read";
constexpr const wchar_t* kSubtitleTooLarge = L"This subtitle file is too large to be shown";

// Replies and property changes carry one of these in the top byte of their id; LoadGate has its own.
enum class Tag : uint64_t { None, Property, Snapshot, FirstPicture, Load, Subtitle, Seek, NewPicture, Landing, Chain, PictureSize };
constexpr uint64_t makeId(Tag tag, uint64_t value) { return static_cast<uint64_t>(tag) << 56 | value; }
constexpr Tag tagOf(uint64_t id) { return static_cast<Tag>(id >> 56); }
constexpr uint64_t valueOf(uint64_t id) { return id & 0x00FF'FFFF'FFFF'FFFF; }

enum class Property : uint64_t { Position, Duration, Paused, AtEnd, Tracks, Picture, Speed, Hwdec, Title, Format, Window, SoundOutput, SoundDevices, Output };
struct Observed {
    Property id;
    const char* name;
    mpv_format format;
    bool snapshot = false;      // asked for once more when a file has opened, so that FileLoaded comes with a full state
};
constexpr Observed kObserved[] = {
    {Property::Position, "time-pos", MPV_FORMAT_DOUBLE},
    {Property::Duration, "duration", MPV_FORMAT_DOUBLE, true},
    {Property::Paused, "pause", MPV_FORMAT_FLAG},
    {Property::AtEnd, "eof-reached", MPV_FORMAT_FLAG},
    {Property::Tracks, "track-list", MPV_FORMAT_NODE, true},
    {Property::Picture, "video-params", MPV_FORMAT_NODE},
    {Property::Speed, "speed", MPV_FORMAT_DOUBLE},
    {Property::Hwdec, "hwdec-current", MPV_FORMAT_STRING},
    {Property::Title, "media-title", MPV_FORMAT_STRING, true},
    {Property::Format, "file-format", MPV_FORMAT_STRING, true},
    {Property::Window, "window-id", MPV_FORMAT_INT64},
    {Property::SoundOutput, "current-ao", MPV_FORMAT_STRING},
};
constexpr Observed kSoundDevices{Property::SoundDevices, "audio-device-list", MPV_FORMAT_NODE};
constexpr Observed kOutput{Property::Output, "osd-dimensions", MPV_FORMAT_NODE};        // of what the engine draws

void observe(const MpvApi& api, mpv_handle* mpv, const Observed& property) {
    api.observe_property(mpv, makeId(Tag::Property, static_cast<uint64_t>(property.id)), property.name, property.format);
}

constexpr const char* kMirrorShader = "//!HOOK MAIN\n//!BIND HOOKED\n//!DESC Atom Player mirror\nvec4 hook() { return HOOKED_tex(";
struct MirrorFile { Mirror mirror; const wchar_t* name; const char* position; };
constexpr MirrorFile kMirrorFiles[] = {
    {{true, false}, L"mirror-h.glsl", "vec2(1.0 - HOOKED_pos.x, HOOKED_pos.y)); }\n"},
    {{false, true}, L"mirror-v.glsl", "vec2(HOOKED_pos.x, 1.0 - HOOKED_pos.y)); }\n"},
    {{true, true}, L"mirror-hv.glsl", "vec2(1.0) - HOOKED_pos); }\n"},
};

// Always with a point, whatever the locale.
std::string decimal(double value) {
    char buffer[400];
    const auto end = std::to_chars(buffer, buffer + sizeof buffer, value, std::chars_format::fixed, 6).ptr;
    return {buffer, end};
}

std::string yesNo(bool on) { return on ? "yes" : "no"; }

bool fileHas(const std::wstring& path, std::string_view content) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    std::string found(content.size() + 1, '\0');
    DWORD read = 0;
    const bool ok = ReadFile(file, found.data(), static_cast<DWORD>(found.size()), &read, nullptr);
    CloseHandle(file);
    return ok && std::string_view(found.data(), read) == content;
}

// The engine takes shaders only from files.
void writeMirrorFiles(const std::wstring& folder) {
    CreateDirectoryW(folder.c_str(), nullptr);
    for (const MirrorFile& shader : kMirrorFiles) {
        const std::wstring path = folder + L"\\" + shader.name;
        const std::string content = std::string(kMirrorShader) + shader.position;
        if (fileHas(path, content)) continue;
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) continue;
        DWORD written;
        WriteFile(file, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
        CloseHandle(file);
    }
}

// On the engine's worker thread, as soon as it runs.
void prepare(const MpvApi& api, mpv_handle* mpv) {
    for (const Observed& property : kObserved) observe(api, mpv, property);
    observe(api, mpv, kOutput);
    writeMirrorFiles(engineCacheFolder());
}

std::wstring failureText(int code, const std::wstring& fileError) {
    switch (code) {
    case MPV_ERROR_LOADING_FAILED: return fileError.empty() ? L"The file cannot be opened" : fileError;
    case MPV_ERROR_UNKNOWN_FORMAT: return L"The file is damaged or not a media file";
    case MPV_ERROR_NOTHING_TO_PLAY: return L"The file has no video or sound that can be played";
    case MPV_ERROR_VO_INIT_FAILED: return L"The picture cannot be shown. A new graphics driver may help.";
    default: return L"The file cannot be played";
    }
}

}  // namespace

struct Player::Impl {
    const std::shared_ptr<Bell> bell = std::make_shared<Bell>();
    std::shared_ptr<Engine> engine = std::make_shared<Engine>(bell);
    std::thread starter;
    mpv_handle* mpv = nullptr;                          // set once the engine is ready
    HWND host = nullptr;
    std::wstring logFile;
    Handler handler;
    PlayerState state;

    // Composition. The chain is a reference of our own (see Engine::takeChain): good until we let go of it.
    Drawing drawing = Drawing::Window;
    ComPtr<IDXGISwapChain> chain;
    ComPtr<ID3D11Device> device;
    SIZE drawnSize{}, wantedSize{}, askedSize{};             // the chain has, shall have, was last told to have
    bool sizing = false;                                // the engine has not answered to askedSize yet
    const char* lost = nullptr;                         // the engine has no output any more: why
    struct Monitor { std::atomic<unsigned> asked{0}; std::atomic<bool> hdr{false}; };
    std::shared_ptr<Monitor> monitor = std::make_shared<Monitor>();     // as last seen

    struct Queued { uint64_t id; Command command; };
    std::vector<Queued> waiting;                        // until the engine is ready, or while `holding`
    struct Event { PlayerEvent type; std::wstring text; };
    std::deque<Event> events;                           // delivered once the engine's own queue is empty

    // The file of the last load(). What the engine reports before it has opened belongs to an older one.
    uint64_t loadSerial = 0;
    int64_t entry = -1;                                 // the engine's number for it, -1 = not known yet
    std::string url;                                    // the path as the engine wants it
    std::string format, pictureCodec;                   // FFmpeg's names for the kind of file and for what the picture is made with
    bool testing = false;                               // open with kPictureTest
    bool starting = false, opened = false;
    bool loadedDue = false;                             // FileLoaded waits for the snapshot
    bool firstPictureDue = false;                       // the first PlaybackRestart waits for the size of the picture
    int snapshotsDue = 0;
    std::wstring fileError;                             // why the engine could not open it
    struct SeekTarget { double seconds; bool exact; };
    std::optional<SeekTarget> seekWhenOpened;
    std::optional<SeekTarget> heading;                  // of the last seek(), until its position has been reported
    bool arrived = false;                               // its frame is on screen, so the next position is the new one
    std::optional<double> firstLength;                  // the first that was reported, 0 = the file has none

    // How far the engine is with the last seek(). Until it has begun, a frame on screen belongs to an older one.
    enum class Jump { Begun, Accepted, Sent } jump = Jump::Begun;
    uint64_t seekSerial = 0;
    std::optional<double> landing;                      // where the last seek() has to arrive, if that is to be checked
    Clock::time_point newsSince;                        // nothing that pump() finds has happened before
    Clock::time_point landedSince;
    bool newPicture = false;                            // since the jump; if there is none, the old one stays and only the sound is there
    double lead = 0;                                    // how far before its target an exact seek starts to read

    SubtitleQueue subtitles{[bell = bell] { bell->ring(); }};
    bool addingSubtitle = false;                        // the engine is busy with one, perhaps still for the previous file
    bool holding = false;                               // the next file waits for that: the engine would add the subtitle to it and may hang
    bool subtitleChosen = false;                        // by the user for this file: the ones found beside it only join the list
    bool subtitlesOff = false;                          // by the user, for all files

    // What a new engine has to be asked for again when the old one lost its output. The rest is in the fields around.
    std::map<std::string, std::string> asked;           // every property that was set, but for the tracks
    std::string sound = "auto", video = "auto";         // the tracks chosen for this file
    std::vector<std::wstring> chosenSubtitles;          // the files added to it by the user
    size_t chosenDue = 0;                               // so many of them the engine does not have yet; each will select itself
    std::optional<double> startAt;                      // where the engine opens it, instead of a jump: that goes wrong right after a choice of tracks
    bool reopening = false;                             // until it is where it was before: the handler has been told of the file already
    struct SubtitleAgain { int id; size_t of; };
    std::optional<SubtitleAgain> subtitleAgain;         // to be selected as soon as there are as many as before
    bool tracksDue = false;                             // state.tracks are still those of the engine before

    // The picture as set by the user, and what the engine has been told.
    int userRotation = 0, fileRotation = 0;
    Mirror mirror, sentMirror;
    CropSettings crop;
    std::string aspect, sentCrop, sentAspect = sourceAspect("", 0);
    PictureSettings picture;
    bool holdMirror = false;                            // the old file's last frame is still on screen
    SourcePicture shown;
    std::string hwdec;

    // Sound. Values set live on the filters are lost at every seek and file change, see syncFilters().
    bool filtersInstalled = false;
    AudioSettings filtersLive, filtersOption;
    Clock::time_point filtersChanged;
    bool loopFile = false, loopSection = false;
    std::string soundOutput;
    const std::string forcedOutput = forcedSoundOutput();
    bool watchingDevices = false;

    bool awake = false;                                 // Windows was asked to keep the display on

    ~Impl() { shutDown(); }

    void startEngine();
    void takeWayOut(const char* why);
    void askAgain();
    void openAgain();
    void leaveEnd();
    size_t subtitleTracks() const { return static_cast<size_t>(std::ranges::count(state.tracks, TrackType::Subtitle, &Track::type)); }
    void askForSize();
    void checkOutput(const mpv_event& answer);
    void keepAwake(bool on);

    void send(Command command, uint64_t id = 0);
    void sendWaiting();
    void set(const char* property, std::string value) { send({"set", property, asked[property] = std::move(value)}); }
    void setTrack(const char* property, std::string value) { send({"set", property, std::move(value)}); }
    void say(std::wstring text);
    void load(const std::wstring& path);
    void open(std::string options);
    void resetPerFile();
    void applyGeometry();
    void sendMirror(Mirror source);
    void setAudio(const AudioSettings& audio);
    void syncFilters();
    void addSubtitle(const std::wstring& path);
    void nextSubtitle();
    void seek(SeekTarget to);
    void chooseLead();
    void setLead(double seconds);

    void pump();
    void adoptEngine();
    void handle(const mpv_event& event);
    void onReply(const mpv_event& event);
    void onLoadReply(uint64_t serial, const mpv_event& event);
    void onOpened();
    void onRestarted();
    void onLanded(std::optional<double> position);
    void reportRestart();
    void onEnded(const mpv_event_end_file& end);
    void onProperty(Property property, const mpv_event_property& change);
    double lengthFrom(double reported);
    void onTracks(const mpv_node& list);
    void onPicture(const mpv_node& parameters);
    void onEngineMessage(const mpv_event_log_message& message);
    void onSoundOutput(std::string_view name);
    void releaseMirror();
    void reportLoaded();
    void updatePictureState();
    void refuseInput() const;
    void forgetFile();
    void closeFile();
    void fail(std::wstring text);
    void emit(PlayerEvent type, std::wstring text = {});
    void deliver();
    void shutDown();
};

// ---------------------------------------------------------------------------------------------------- commands

void Player::Impl::send(Command command, uint64_t id) {
    if (!mpv || holding) {
        const bool failed = engine->started && !engine->mpv;
        if (!failed) waiting.push_back({id, std::move(command)});
        return;
    }
    std::vector<const char*> arguments;
    arguments.reserve(command.size() + 1);
    for (const std::string& argument : command) arguments.push_back(argument.c_str());
    arguments.push_back(nullptr);
    engine->api.command_async(mpv, id, arguments.data());
}

void Player::Impl::sendWaiting() {
    for (Queued& queued : std::exchange(waiting, {})) send(std::move(queued.command), queued.id);
}

void Player::Impl::say(std::wstring text) {
    emit(PlayerEvent::Message, std::move(text));
    bell->ring();
}

void Player::Impl::load(const std::wstring& path) {
    ++loadSerial;
    forgetFile();
    url.clear();
    if (drawing == Drawing::Composition && mpv && monitor->hdr) takeWayOut("hdr");      // not in the middle of a film
    const std::optional<std::wstring> file = localMediaPath(path);
    if (!file) {
        send({"stop"});
        fail(kPathRefused);
        bell->ring();
        return;
    }
    syncFilters();
    holding = addingSubtitle;
    url = toUtf8(*file);
    testing = true;
    open(kPictureTest);
    subtitles.find(*file);
    // The old file has stopped by the time the engine gets to these.
    holdMirror = sentMirror != Mirror{};
    resetPerFile();
    set("pause", "no");
}

void Player::Impl::open(std::string options) {
    entry = -1;
    starting = false;
    // Else the engine would keep the numbers of the tracks that were chosen for the last film; this one may not have so many.
    if (!testing) {
        options += ",aid=" + sound + (video == "auto" ? "" : ",vid=" + video) + (subtitlesOff ? ",sid=no" : ",sid=auto");
        if (startAt) options += ",start=" + decimal(*startAt);
    }
    send({"loadfile", url, "replace", "-1", std::move(options)}, makeId(Tag::Load, loadSerial));
}

void Player::Impl::resetPerFile() {
    userRotation = 0;
    mirror = {};
    crop = {};
    aspect.clear();
    loopSection = false;
    set("video-rotate", "0");
    set("ab-loop-a", "no");
    set("ab-loop-b", "no");
    set("sub-delay", "0");
    set("speed", "1");
    applyGeometry();
}

// Mirror, crop and aspect are meant as seen on screen, so they change with the rotation.
void Player::Impl::applyGeometry() {
    const int rotation = normalRotation(userRotation + fileRotation);
    if (!holdMirror) sendMirror(sourceMirror(mirror, rotation));
    if (std::string rect = cropRect(sourceCrop(crop, mirror, rotation), shown); rect != sentCrop)
        set("video-crop", sentCrop = std::move(rect));
    if (std::string ratio = sourceAspect(aspect, rotation); ratio != sentAspect)
        set("video-aspect-override", sentAspect = std::move(ratio));
}

void Player::Impl::sendMirror(Mirror source) {
    if (source == sentMirror) return;
    sentMirror = source;
    send({"change-list", "glsl-shaders", "clr", ""});
    for (const MirrorFile& shader : kMirrorFiles)
        if (shader.mirror == source) send({"change-list", "glsl-shaders", "append", toUtf8(engineCacheFolder() + L"\\" + shader.name)});
}

void Player::Impl::setAudio(const AudioSettings& audio) {
    set("volume", std::to_string(engineVolume(audio)));
    if (!filtersInstalled) {
        if (!needsChain(audio)) return;
        send({"af", "set", buildChain(audio)});
        filtersInstalled = true;
        filtersLive = filtersOption = audio;
        return;
    }
    for (const FilterCommand& update : chainUpdates(filtersLive, audio))
        send({"af-command", "atom", update.command, update.argument, update.target});
    filtersLive = audio;
    filtersChanged = Clock::now();
}

// The engine builds the filters anew from its "af" option at every seek, file and sound track. Bringing the option up to
// date costs 5 ms of silence, so it is done where the sound is cut anyway and not on every step of a slider.
void Player::Impl::syncFilters() {
    if (!filtersInstalled || chainUpdates(filtersOption, filtersLive).empty()) return;
    send({"af", "set", buildChain(filtersLive)});
    filtersOption = filtersLive;
}

void Player::Impl::addSubtitle(const std::wstring& path) {
    const std::optional<std::wstring> file = localMediaPath(path);
    if (!file) return say(kPathRefused);
    subtitleChosen = true;
    subtitlesOff = false;
    subtitleAgain.reset();
    if (std::ranges::find(chosenSubtitles, *file) == chosenSubtitles.end()) chosenSubtitles.push_back(*file);
    ++chosenDue;
    subtitles.choose(*file);
}

// One after the other: the engine opens them on threads of its own, and the last one chosen is the one to show.
void Player::Impl::nextSubtitle() {
    while (opened && !addingSubtitle) {
        const std::optional<SubtitleQueue::File> file = subtitles.next();
        if (!file) return;
        if (file->check != SubtitleCheck::Fine) {
            --chosenDue;                    // of those found by themselves only the good ones come this far
            std::erase(chosenSubtitles, file->path);
            say(file->check == SubtitleCheck::TooLarge ? kSubtitleTooLarge : kSubtitleUnreadable);
            continue;
        }
        const bool select = file->preferred && !subtitleChosen && !subtitlesOff;
        const char* how = file->chosen && !subtitlesOff ? "cached" : select ? "select" : "auto";    // "cached" selects it if it is in the list already
        send({"sub-add", toUtf8(file->path), how}, makeId(Tag::Subtitle, loadSerial << 1 | static_cast<uint64_t>(file->chosen)));
        addingSubtitle = true;
    }
}

void Player::Impl::seek(SeekTarget to) {
    if (!state.seekable) {
        emit(PlayerEvent::PlaybackRestart);
        return bell->ring();
    }
    jump = Jump::Sent;
    heading = to;
    arrived = false;
    landing = to.exact ? std::optional(to.seconds) : std::nullopt;
    send({"seek", decimal(to.seconds), to.exact ? "absolute+exact" : "absolute+keyframes"}, makeId(Tag::Seek, ++seekSerial));
}

void Player::Impl::chooseLead() {
    if (lead < kLongLead) setLead(isRecording(format) || pictureCodec == "vvc" ? kLead : 0);
}

void Player::Impl::setLead(double seconds) {
    if (lead != seconds) set("hr-seek-demuxer-offset", decimal(lead = seconds));
}

// ------------------------------------------------------------------------------------------------------ events

void Player::Impl::pump() {
    newsSince = bell->rungAt;
    bell->rung = false;             // first, so that anything new posts another message
    if (!mpv && engine->started) adoptEngine();
    while (mpv && !lost) {
        const mpv_event& event = *engine->api.wait_event(mpv, 0);
        if (event.event_id == MPV_EVENT_NONE || event.event_id == MPV_EVENT_SHUTDOWN) break;
        handle(event);
    }
    if (lost) takeWayOut(std::exchange(lost, nullptr));
    nextSubtitle();
    if (subtitleAgain && !tracksDue && chosenDue == 0 && subtitleTracks() >= subtitleAgain->of)
        setTrack("sid", std::to_string(std::exchange(subtitleAgain, std::nullopt)->id));
    // A loop jumps back by itself, without a seek() that could bring the filters up to date first.
    if ((loopFile || loopSection) && Clock::now() - filtersChanged > kAudioRest) syncFilters();
    keepAwake(!url.empty() && !state.paused && !state.atEnd);
    deliver();
}

void Player::Impl::adoptEngine() {
    if (!starter.joinable()) return;        // it failed, and that has been reported
    starter.join();
    if (!engine->mpv) {
        waiting.clear();
        url.clear();
        emit(PlayerEvent::StartFailed, engine->error);
        return;
    }
    mpv = engine->mpv;
    engine->api.set_wakeup_callback(mpv, [](void* context) { static_cast<Bell*>(context)->ring(); }, bell.get());
    sendWaiting();
    if (!std::exchange(state.ready, true)) emit(PlayerEvent::Ready);
    chain = std::move(engine->chain);
    device = std::move(engine->device);
    drawnSize = askedSize;
    if (chain || drawing != engine->drawing) emit(PlayerEvent::PictureChanged);
    drawing = engine->drawing;
    askForSize();
}

void Player::Impl::handle(const mpv_event& event) {
    if (engine->gate.handle(event, engine->api, mpv)) {
        fail(L"The file tried to open something else and was stopped");
        return;
    }
    switch (event.event_id) {
    case MPV_EVENT_COMMAND_REPLY:
    case MPV_EVENT_GET_PROPERTY_REPLY: onReply(event); break;
    case MPV_EVENT_PROPERTY_CHANGE:
        onProperty(static_cast<Property>(valueOf(event.reply_userdata)), *static_cast<const mpv_event_property*>(event.data));
        break;
    case MPV_EVENT_START_FILE:
        starting = static_cast<const mpv_event_start_file*>(event.data)->playlist_entry_id == entry;
        fileError.clear();
        break;
    case MPV_EVENT_FILE_LOADED:
        if (starting) onOpened();
        break;
    case MPV_EVENT_END_FILE: onEnded(*static_cast<const mpv_event_end_file*>(event.data)); break;
    case MPV_EVENT_SEEK:
        if (jump == Jump::Accepted) jump = Jump::Begun;
        break;
    case MPV_EVENT_PLAYBACK_RESTART:
        if (opened) onRestarted();
        break;
    case MPV_EVENT_VIDEO_RECONFIG:
        refuseInput();
        if (chain) engine->api.get_property_async(mpv, makeId(Tag::Chain, 0), "display-swapchain", MPV_FORMAT_INT64);
        if (opened) releaseMirror();
        break;
    case MPV_EVENT_AUDIO_RECONFIG: syncFilters(); break;
    case MPV_EVENT_LOG_MESSAGE: onEngineMessage(*static_cast<const mpv_event_log_message*>(event.data)); break;
    default: break;
    }
}

void Player::Impl::onReply(const mpv_event& event) {
    const uint64_t value = valueOf(event.reply_userdata);
    switch (tagOf(event.reply_userdata)) {
    case Tag::Load: onLoadReply(value, event); break;
    case Tag::Snapshot:
        if (value >> 8 != loadSerial || !opened) break;
        onProperty(static_cast<Property>(value & 0xFF), *static_cast<const mpv_event_property*>(event.data));
        if (--snapshotsDue > 0) break;
        reportLoaded();
        if (seekWhenOpened) seek(*std::exchange(seekWhenOpened, std::nullopt));         // the engine did not name the kind of file
        break;
    case Tag::FirstPicture:
        if (value != loadSerial || !opened) break;
        onProperty(Property::Picture, *static_cast<const mpv_event_property*>(event.data));
        emit(PlayerEvent::PlaybackRestart);
        break;
    case Tag::Subtitle:
        addingSubtitle = false;
        if (std::exchange(holding, false)) sendWaiting();
        if (value != (loadSerial << 1 | 1)) break;
        --chosenDue;
        if (event.error < 0) say(kSubtitleUnreadable);
        break;
    case Tag::Seek:
        if (value == seekSerial) jump = event.error < 0 ? Jump::Begun : Jump::Accepted;
        break;
    case Tag::NewPicture:
        if (value == seekSerial) newPicture = event.error >= 0;
        break;
    case Tag::Landing:
        if (const auto& at = *static_cast<const mpv_event_property*>(event.data); value == seekSerial)
            onLanded(at.format == MPV_FORMAT_DOUBLE ? std::optional(*static_cast<const double*>(at.data)) : std::nullopt);
        break;
    case Tag::Chain: checkOutput(event); break;
    case Tag::PictureSize:
        sizing = false;
        askForSize();
        break;
    case Tag::Property: onProperty(static_cast<Property>(value), *static_cast<const mpv_event_property*>(event.data)); break;
    default: break;
    }
}

void Player::Impl::onLoadReply(uint64_t serial, const mpv_event& event) {
    const int64_t id = static_cast<int64_t>(number(static_cast<const mpv_event_command*>(event.data)->result, "playlist_entry_id", -1));
    if (id >= 0) engine->gate.expect(id);
    if (serial != loadSerial) return;
    entry = id;
    if (id < 0) fail(failureText(event.error, {}));
}

void Player::Impl::onOpened() {
    if (std::exchange(testing, false)) return open(kHardwareAllowed);
    starting = false;
    opened = loadedDue = firstPictureDue = true;
    for (const Observed& property : kObserved) {
        if (!property.snapshot) continue;
        const uint64_t id = makeId(Tag::Snapshot, loadSerial << 8 | static_cast<uint64_t>(property.id));
        engine->api.get_property_async(mpv, id, property.name, property.format);
        ++snapshotsDue;
    }
}

void Player::Impl::reportLoaded() {
    if (!std::exchange(loadedDue, false)) return;
    state.loaded = true;
    updatePictureState();
    if (!state.hasVideo) releaseMirror();
    if (!reopening) emit(PlayerEvent::FileLoaded);
    emit(PlayerEvent::StateChanged);
    if (state.atEnd && !loopFile && !reopening) emit(PlayerEvent::EndReached);
}

// Property changes arrive behind all other events, so the position and the size of a new picture have to be fetched.
void Player::Impl::onRestarted() {
    reportLoaded();
    if (jump != Jump::Begun) return;
    if (!landing || !mayMiss(format) || lead == kLongLead) return reportRestart();
    landedSince = newsSince;
    engine->api.get_property_async(mpv, makeId(Tag::NewPicture, seekSerial), "estimated-vf-fps", MPV_FORMAT_DOUBLE);     // of the pictures since
    engine->api.get_property_async(mpv, makeId(Tag::Landing, seekSerial), "time-pos", MPV_FORMAT_DOUBLE);
}

void Player::Impl::onLanded(std::optional<double> position) {
    const std::optional<double> target = std::exchange(landing, std::nullopt);
    const double played = state.paused ? 0 : std::chrono::duration<double>(Clock::now() - landedSince).count() * state.speed;
    const bool onTarget = target && position && *position >= *target - kOffTarget && *position <= *target + kOffTarget + played;
    if (!target || !position || (onTarget && (newPicture || !state.hasVideo))) return reportRestart();
    setLead(kLongLead);
    seek({*target, true});
}

void Player::Impl::reportRestart() {
    arrived = true;
    if (std::exchange(startAt, std::nullopt))
        engine->api.get_property_async(mpv, makeId(Tag::Property, static_cast<uint64_t>(Property::Position)), "time-pos", MPV_FORMAT_DOUBLE);
    if (!seekWhenOpened && std::exchange(reopening, false) && !state.atEnd)
        engine->api.get_property_async(mpv, makeId(Tag::Property, static_cast<uint64_t>(Property::AtEnd)), "eof-reached", MPV_FORMAT_FLAG);
    if (std::exchange(firstPictureDue, false) && state.hasVideo)
        engine->api.get_property_async(mpv, makeId(Tag::FirstPicture, loadSerial), "video-params", MPV_FORMAT_NODE);
    else
        emit(PlayerEvent::PlaybackRestart);
}

void Player::Impl::onEnded(const mpv_event_end_file& end) {
    if (entry < 0 || end.playlist_entry_id != entry) return;
    switch (end.reason) {
    case MPV_END_FILE_REASON_ERROR:
        if (end.error == MPV_ERROR_VO_INIT_FAILED && drawing == Drawing::Composition) lost = "output";
        else if (end.error == MPV_ERROR_NOTHING_TO_PLAY && std::exchange(testing, false)) open(kSoftwareOnly);       // sound, or a damaged picture
        else fail(failureText(end.error, fileError));
        break;
    case MPV_END_FILE_REASON_REDIRECT:
        send({"stop"});
        fail(L"Playlist files cannot be opened. Open the media files themselves.");
        break;
    case MPV_END_FILE_REASON_EOF:       // keep-open prevents this for ordinary files
        reportLoaded();
        state.atEnd = true;
        emit(PlayerEvent::EndReached);
        break;
    default: break;                     // stop() and load() have dealt with it
    }
}

// For a file that does not tell its length the engine reports how far it has read: from 0 on, growing while it plays.
double Player::Impl::lengthFrom(double reported) {
    constexpr double kCorrection = 1;       // seconds that an estimate may turn out too short
    if (!firstLength) firstLength = reported;
    if (reported > *firstLength + kCorrection) firstLength = 0;
    return *firstLength > 0 ? reported : -1;
}

void Player::Impl::onProperty(Property property, const mpv_event_property& change) {
    const bool known = change.format != MPV_FORMAT_NONE;
    const auto real = [&change] { return *static_cast<const double*>(change.data); };
    const bool yes = change.format == MPV_FORMAT_FLAG && *static_cast<const int*>(change.data);
    const std::string_view string = change.format == MPV_FORMAT_STRING ? *static_cast<const char* const*>(change.data) : "";
    const mpv_node* node = change.format == MPV_FORMAT_NODE ? static_cast<const mpv_node*>(change.data) : nullptr;

    switch (property) {
    // These outlive a file.
    case Property::Paused: state.paused = yes; break;
    case Property::Speed: state.speed = known ? real() : 1.0; break;
    case Property::Hwdec:
        hwdec = string == "no" ? "" : string;
        updatePictureState();
        break;
    case Property::Picture:
        if (!node) return;                  // between two files
        onPicture(*node);
        break;
    case Property::Window: refuseInput(); return;
    case Property::SoundOutput: onSoundOutput(string); return;
    case Property::SoundDevices:
        if (soundOutput == "null") send({"ao-reload"});
        return;
    case Property::Output:
        if (!node || drawing != Drawing::Composition) return;
        if (const SIZE now{std::lround(number(*node, "w")), std::lround(number(*node, "h"))}; now.cx > 0 && now.cy > 0 && (now.cx != drawnSize.cx || now.cy != drawnSize.cy)) {
            drawnSize = now;
            emit(PlayerEvent::PictureChanged);
        }
        return;

    // These belong to the current file.
    case Property::Position:
        if (!opened || !known) return;
        if (device && state.hasVideo && deviceLost(device.Get())) {         // the picture stands still, and nobody says so
            lost = "device";
            return;                         // this place counts only when its picture has been shown
        }
        if (reopening) return;
        if (std::exchange(arrived, false)) heading.reset();
        state.position = std::max(0.0, real());
        if (state.loaded) emit(PlayerEvent::PositionChanged);
        return;
    case Property::Duration:
        if (!opened) return;
        state.duration = known ? lengthFrom(real()) : -1;
        break;
    case Property::AtEnd:
        if (!opened || reopening || state.atEnd == yes) return;
        state.atEnd = yes;
        if (yes && state.loaded && !loopFile) emit(PlayerEvent::EndReached);
        break;
    case Property::Tracks:
        if (!opened || !node) return;
        onTracks(*node);
        break;
    case Property::Title:
        if (!opened) return;
        state.mediaTitle = displayText(string);
        break;
    case Property::Format:
        if (!opened || !known) return;
        format = string;
        state.seekable = hasTimes(format);
        chooseLead();
        if (seekWhenOpened) seek(*std::exchange(seekWhenOpened, std::nullopt));
        break;
    }
    emit(PlayerEvent::StateChanged);
}

void Player::Impl::onTracks(const mpv_node& list) {
    state.tracks.clear();
    state.hasVideo = false;
    pictureCodec.clear();
    if (list.format != MPV_FORMAT_NODE_ARRAY) return;
    const size_t count = std::min(static_cast<size_t>(std::max(list.u.list->num, 0)), kMaxTracks);
    for (const mpv_node& node : std::span(list.u.list->values, count)) {
        const std::string_view kind = text(node, "type");
        TrackInfo info;
        info.type = kind == "audio" ? TrackType::Audio : kind == "sub" ? TrackType::Subtitle : TrackType::Video;
        if (info.type == TrackType::Video && flag(node, "albumart")) continue;
        info.number = static_cast<int>(number(node, "id"));
        info.title = text(node, "title");
        info.language = text(node, "lang");
        info.codec = text(node, "codec");
        info.channels = text(node, "demux-channels");
        info.externalFile = text(node, "external-filename");
        info.forced = flag(node, "forced");
        info.hearingImpaired = flag(node, "hearing-impaired");
        const bool selected = flag(node, "selected");
        if (info.type == TrackType::Video && selected) {
            state.hasVideo = true;
            pictureCodec = info.codec;
            fileRotation = normalRotation(static_cast<int>(number(node, "demux-rotation")));
        }
        state.tracks.push_back({info.number, info.type, trackLabel(info), selected, flag(node, "external")});
    }
    tracksDue = false;
    chooseLead();
    updatePictureState();
    applyGeometry();
}

void Player::Impl::onPicture(const mpv_node& parameters) {
    const auto value = [&parameters](const char* key) { return static_cast<int>(number(parameters, key)); };
    shown = {value("crop-x"), value("crop-y"), value("crop-w"), value("crop-h"), value("dw"), value("dh"), normalRotation(value("rotate"))};
    updatePictureState();
    applyGeometry();
}

void Player::Impl::onEngineMessage(const mpv_event_log_message& message) {
    if (std::string_view(message.prefix) != "file") return;
    const std::string_view line = message.text;
    if (line.ends_with("No such file or directory\n")) fileError = L"The file was not found";
    if (line.ends_with("Permission denied\n"))
        fileError = L"The file cannot be read. Another program may be using it, or you have no permission.";
}

// Without any sound device the engine falls back to silence and would stay there. Try again when the devices change.
void Player::Impl::onSoundOutput(std::string_view name) {
    soundOutput = name;
    if (soundOutput == "null" && forcedOutput != "null" && !std::exchange(watchingDevices, true)) observe(engine->api, mpv, kSoundDevices);
}

void Player::Impl::releaseMirror() {
    if (std::exchange(holdMirror, false)) applyGeometry();
}

// As on screen, the previous picture stays in the state until the next file has opened.
void Player::Impl::updatePictureState() {
    if (!opened && state.hasVideo) return;
    const Size size = state.hasVideo ? sizeOnScreen(sourceCrop(crop, mirror, shown.rotation), shown) : Size{};
    state.videoWidth = size.width;
    state.videoHeight = size.height;
    state.hwdec = state.hasVideo ? hwdec : "";
}

// Mouse and keyboard belong to the host window. The engine's window covers it and runs on a thread of its own.
void Player::Impl::refuseInput() const {
    for (HWND child = GetWindow(host, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        if (GetWindowThreadProcessId(child, nullptr) != GetCurrentThreadId() && IsWindowEnabled(child)) EnableWindow(child, FALSE);
}

// Nothing of the previous file may be reported any more, not even what is already waiting for the handler.
void Player::Impl::forgetFile() {
    testing = starting = opened = loadedDue = firstPictureDue = false;
    snapshotsDue = 0;
    entry = -1;
    seekWhenOpened.reset();
    heading.reset();
    startAt.reset();
    arrived = false;
    reopening = false;
    subtitleAgain.reset();
    sound = video = "auto";
    chosenSubtitles.clear();
    chosenDue = 0;
    tracksDue = false;
    format.clear();
    setLead(0);
    jump = Jump::Begun;
    landing.reset();
    ++seekSerial;
    subtitles.reset();
    subtitleChosen = false;
    firstLength.reset();
    state.loaded = state.atEnd = false;
    state.position = 0;
    state.duration = -1;
    state.seekable = true;
    std::erase_if(events, [](const Event& event) {
        return event.type != PlayerEvent::Ready && event.type != PlayerEvent::StartFailed && event.type != PlayerEvent::StateChanged &&
               event.type != PlayerEvent::PictureChanged;
    });
}

void Player::Impl::closeFile() {
    forgetFile();
    url.clear();
    state.hasVideo = false;
    state.tracks.clear();
    state.mediaTitle.clear();
    updatePictureState();
    releaseMirror();
    emit(PlayerEvent::StateChanged);
}

void Player::Impl::fail(std::wstring text) {
    closeFile();
    emit(PlayerEvent::FileFailed, std::move(text));
}

void Player::Impl::emit(PlayerEvent type, std::wstring text) {
    const bool repeats = type == PlayerEvent::StateChanged || type == PlayerEvent::PositionChanged || type == PlayerEvent::PictureChanged;
    if (repeats && std::ranges::find(events, type, &Event::type) != events.end()) return;     // the handler reads the latest state
    events.push_back({type, std::move(text)});
}

// The handler may call back into the player, or run a message loop that calls pump() again.
void Player::Impl::deliver() {
    while (!events.empty()) {
        const Event event = std::move(events.front());
        events.pop_front();
        if (handler) handler(event.type, event.text);
    }
}

void Player::Impl::shutDown() {
    keepAwake(false);
    if (!starter.joinable() && !mpv) return;
    if (mpv) engine->api.set_wakeup_callback(mpv, nullptr, nullptr);
    chain.Reset();                          // the engine's threads take the output apart, not this one
    device.Reset();
    ShowWindow(host, SW_HIDE);
    std::thread closer([engine = engine, starter = std::move(starter)]() mutable {
        if (starter.joinable()) starter.join();
        engine->end();
    });
    // The engine's window closes on its own thread and may need an answer from this one.
    const HANDLE done = closer.native_handle();
    const ULONGLONG until = GetTickCount64() + kShutdownMs;
    for (ULONGLONG now = GetTickCount64(); now < until; now = GetTickCount64()) {
        if (MsgWaitForMultipleObjects(1, &done, FALSE, static_cast<DWORD>(until - now), QS_SENDMESSAGE) != WAIT_OBJECT_0 + 1) break;
        MSG message;
        PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
    if (WaitForSingleObject(done, 0) == WAIT_OBJECT_0) closer.join();
    else closer.detach();
}

// ------------------------------------------------------------------------------------------ the two ways of drawing

// What was asked of an earlier engine is set before anything is observed. Else this one would first tell what it does by itself, and a
// paused film would look as if it played.
void Player::Impl::startEngine() {
    const auto prepareAgain = [asked = asked](const MpvApi& api, mpv_handle* mpv) {
        for (const auto& [property, value] : asked) api.set_property_string(mpv, property.c_str(), value.c_str());
        prepare(api, mpv);
    };
    starter = std::thread([engine = engine, setup = Engine::Setup{drawing, host, wantedSize, logFile, prepareAgain}] {
        engine->start(setup);
        engine->started = true;
        engine->bell->ring();
    });
}

// One size at a time, and then the newest: while a window is resized there are more of them than the engine can follow.
void Player::Impl::askForSize() {
    if (!mpv || drawing != Drawing::Composition || sizing || (askedSize.cx == wantedSize.cx && askedSize.cy == wantedSize.cy)) return;
    askedSize = wantedSize;
    sizing = true;
    const std::string value = pictureSizeOption(askedSize);
    const char* command[] = {"set", "d3d11-composition-size", value.c_str(), nullptr};
    engine->api.command_async(mpv, makeId(Tag::PictureSize, 0), command);       // past the queue of send(): it has nothing to do with files
}

// The engine never builds an output again by itself, only for the next file, and then another one. An address that it names now
// may be freed before it is followed, so it is only compared.
void Player::Impl::checkOutput(const mpv_event& answer) {
    const auto& property = *static_cast<const mpv_event_property*>(answer.data);
    const int64_t address = answer.error >= 0 && property.format == MPV_FORMAT_INT64 ? *static_cast<const int64_t*>(property.data) : 0;
    if (chain && address != reinterpret_cast<int64_t>(chain.Get())) lost = "output";
}

// Another engine takes over, with a window of its own, and goes on where this one was.
void Player::Impl::takeWayOut(const char* why) {
    log::write("drawing", std::string("way=window why=") + why);
    const std::shared_ptr<Engine> old = std::exchange(engine, std::make_shared<Engine>(bell));
    engine->api = old->api;
    old->api.set_wakeup_callback(mpv, nullptr, nullptr);
    mpv = nullptr;
    chain.Reset();
    device.Reset();
    drawing = Drawing::Window;
    if (handler) handler(PlayerEvent::PictureChanged, {});          // at once: the picture leaves the window before its engine ends
    std::thread([old] { old->end(); }).detach();                    // it touches only what it holds itself
    if (!logFile.empty()) logFile += L".2";                         // the old engine still writes to its own
    startEngine();
    askAgain();
}

// For all that is no property, see startEngine().
void Player::Impl::askAgain() {
    waiting.clear();
    holding = addingSubtitle = false;
    sentMirror = {};
    holdMirror = false;
    applyGeometry();
    if (filtersInstalled) send({"af", "set", buildChain(filtersOption = filtersLive)});
    soundOutput.clear();
    watchingDevices = false;
    if (!url.empty()) openAgain();
}

void Player::Impl::openAgain() {
    reopening |= state.loaded;
    if (heading) startAt = heading->seconds;
    else if (state.loaded && state.position > 0) startAt = state.position;
    if (!state.seekable) startAt.reset();
    if (heading || seekWhenOpened) leaveEnd();
    if (const auto shownNow = std::ranges::find_if(state.tracks, [](const Track& t) { return t.type == TrackType::Subtitle && t.selected; });
        state.loaded && !subtitleAgain && chosenDue == 0 && shownNow != state.tracks.end())
        subtitleAgain = {shownNow->id, subtitleTracks()};
    opened = loadedDue = firstPictureDue = false;
    snapshotsDue = 0;
    format.clear();
    firstLength.reset();
    jump = Jump::Begun;
    landing.reset();
    ++seekSerial;
    fileError.clear();
    testing = true;
    open(kPictureTest);
    subtitles.reset();
    subtitles.find(fromUtf8(url));
    for (const std::wstring& path : chosenSubtitles) subtitles.choose(path);
    chosenDue = chosenSubtitles.size();
    tracksDue = true;
}

// A jump away from the end. While another engine takes over, its own word about the end is not heard.
void Player::Impl::leaveEnd() {
    if (reopening && std::exchange(state.atEnd, false)) emit(PlayerEvent::StateChanged);
}

// As 1.0.0 did through the engine's window: while anything plays, also sound alone. This thread's wish ends with it.
void Player::Impl::keepAwake(bool on) {
    if (std::exchange(awake, on) == on) return;
    SetThreadExecutionState(on ? ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
}

// --------------------------------------------------------------------------------------------------- interface

Player::Player() : impl_(std::make_unique<Impl>()) {}
Player::~Player() = default;

void Player::start(HWND videoHost, HWND notifyWnd, UINT notifyMsg, Handler handler, const std::wstring& logFile, Drawing drawing) {
    impl_->host = videoHost;
    impl_->handler = std::move(handler);
    impl_->bell->window = notifyWnd;
    impl_->bell->message = notifyMsg;
    impl_->logFile = logFile;
    impl_->drawing = drawing;
    if (impl_->wantedSize.cx <= 0) {
        RECT area{};
        GetClientRect(videoHost, &area);
        impl_->wantedSize = {std::max(1L, area.right), std::max(1L, area.bottom)};
    }
    impl_->askedSize = impl_->wantedSize;
    impl_->startEngine();
}

void Player::pump() { impl_->pump(); }
const PlayerState& Player::state() const { return impl_->state; }

Drawing Player::drawing() const { return impl_->drawing; }
IDXGISwapChain* Player::picture() const { return impl_->chain.Get(); }
SIZE Player::pictureSize() const { return impl_->chain ? impl_->drawnSize : SIZE{}; }

void Player::setPictureSize(SIZE px) {
    if (px.cx <= 0 || px.cy <= 0) return;
    impl_->wantedSize = px;
    impl_->askForSize();
}

void Player::screenChanged() {
    if (impl_->drawing != Drawing::Composition) return;
    std::thread([host = impl_->host, monitor = impl_->monitor, mine = ++impl_->monitor->asked] {
        const bool hdr = shownInHdr(host);
        if (monitor->asked == mine) monitor->hdr = hdr;         // else a later question gets the later answer
    }).detach();
}

void Player::load(const std::wstring& path) { impl_->load(path); }

void Player::stop() {
    ++impl_->loadSerial;
    impl_->send({"stop"});
    impl_->closeFile();
    impl_->bell->ring();
}

void Player::setPaused(bool paused) { impl_->set("pause", yesNo(paused)); }

void Player::seek(double seconds, bool exact) {
    impl_->leaveEnd();
    if (impl_->format.empty() && (!impl_->opened || impl_->snapshotsDue > 0)) {
        impl_->seekWhenOpened = {seconds, exact};       // how to do it depends on the kind of file
    } else {
        impl_->syncFilters();
        impl_->seek({seconds, exact});
    }
}

void Player::frameStep(bool forward) {
    impl_->syncFilters();       // a step back is a seek
    impl_->asked["pause"] = "yes";
    if (forward) impl_->send({"frame-step", "1", "mute"});
    else if (impl_->state.seekable) impl_->send({"frame-back-step"});
}

void Player::setSpeed(double speed) { impl_->set("speed", decimal(speed)); }

void Player::setLoopFile(bool on) {
    impl_->loopFile = on;
    impl_->set("loop-file", on ? "inf" : "no");
}

void Player::setAbLoop(std::optional<double> a, std::optional<double> b) {
    impl_->loopSection = a && b;
    impl_->set("ab-loop-a", a ? decimal(*a) : "no");
    impl_->set("ab-loop-b", b ? decimal(*b) : "no");
}

void Player::setAudio(const AudioSettings& audio) { impl_->setAudio(audio); }
void Player::setMuted(bool muted) { impl_->set("mute", yesNo(muted)); }

void Player::selectTrack(TrackType type, int id) {
    const std::string choice = id > 0 ? std::to_string(id) : "no";
    switch (type) {
    case TrackType::Audio:
        impl_->syncFilters();
        impl_->setTrack("aid", impl_->sound = choice);
        break;
    case TrackType::Subtitle:
        impl_->subtitleChosen = true;
        impl_->subtitlesOff = id <= 0;
        impl_->subtitleAgain.reset();
        if (id > 0 && impl_->reopening && !impl_->opened) impl_->subtitleAgain = {id, impl_->subtitleTracks()};     // the new engine has none yet
        impl_->setTrack("sid", choice);
        break;
    case TrackType::Video:
        impl_->setTrack("hwdec", "no");         // see kPictureTest
        impl_->setTrack("vid", impl_->video = choice);
        impl_->setTrack("hwdec", "auto-safe");
        break;
    }
}

void Player::addSubtitle(const std::wstring& path) { impl_->addSubtitle(path); }
void Player::setSubtitleDelay(double seconds) { impl_->set("sub-delay", decimal(seconds)); }
void Player::setSubtitleScale(double scale) { impl_->set("sub-scale", decimal(std::clamp(scale, 0.5, 2.5))); }

void Player::setPicture(const PictureSettings& picture) {
    PictureSettings& sent = impl_->picture;
    const auto update = [this](const char* property, int& old, int value) {
        if (old != value) impl_->set(property, std::to_string(old = value));
    };
    update("brightness", sent.brightness, picture.brightness);
    update("contrast", sent.contrast, picture.contrast);
    update("saturation", sent.saturation, picture.saturation);
    update("gamma", sent.gamma, picture.gamma);
    update("hue", sent.hue, picture.hue);
}

void Player::setRotation(int degrees) {
    impl_->userRotation = normalRotation(degrees);
    impl_->set("video-rotate", std::to_string(impl_->userRotation));
    impl_->applyGeometry();
}

void Player::setMirror(bool horizontal, bool vertical) {
    impl_->mirror = {horizontal, vertical};
    impl_->applyGeometry();
}

void Player::setCrop(const CropSettings& crop) {
    impl_->crop = crop;
    impl_->applyGeometry();
}

void Player::setAspect(const std::string& aspect) {
    impl_->aspect = aspect;
    impl_->applyGeometry();
}

void Player::resetPerFileSettings() { impl_->resetPerFile(); }

}  // namespace atom
