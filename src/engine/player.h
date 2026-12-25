// Asynchronous wrapper around libmpv. Every method is called on the UI thread and never blocks it.
// libmpv-2.dll is loaded on a worker thread; calls made before it is ready are queued in order.
#pragma once
#include <windows.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "core/audio_chain.h"
#include "engine/drawing.h"

struct IDXGISwapChain;

namespace atom {

enum class TrackType { Video, Audio, Subtitle };
struct Track {
    int id = 0;
    TrackType type = TrackType::Video;
    std::wstring label;         // "English (AAC 5.1)", "Commentary", "Track 2", external subtitles: file name
    bool selected = false;
    bool external = false;
    bool operator==(const Track&) const = default;
};

struct PlayerState {
    bool ready = false;
    bool loaded = false;        // a file is open
    bool paused = false;
    bool atEnd = false;         // eof-reached: last frame is held
    bool hasVideo = false;      // a real video track is shown (cover art counts as false)
    double position = 0;
    double duration = -1;       // -1 = unknown
    bool seekable = true;       // false: a bare stream of pictures without any times. It only plays from start to end.
    int videoWidth = 0, videoHeight = 0;   // display size after aspect, crop and rotation
    double speed = 1.0;
    std::string hwdec;          // "d3d11va", "" = software
    std::wstring mediaTitle;
    std::vector<Track> tracks;
};

enum class PlayerEvent {
    Ready,
    StartFailed,        // libmpv missing, changed (engine_file.h), broken, or a security option was refused; text = reason
    FileLoaded,
    FileFailed,         // text = plain reason
    EndReached,         // natural end or a seek to the end; the last frame stays. Never sent while loop-file is on.
    PlaybackRestart,    // first frame after load or seek is on screen. A seek that a newer one has overtaken reports nothing.
    PositionChanged,
    StateChanged,       // anything else in PlayerState
    PictureChanged,     // see picture(): another swap chain or none, another size of it, or another way of drawing
    Message,            // text = a sentence for the user, such as why a subtitle file was refused
};

struct PictureSettings { int brightness = 0, contrast = 0, saturation = 0, gamma = 0, hue = 0;   // -100..100
    bool operator==(const PictureSettings&) const = default; };
struct CropSettings { double left = 0, top = 0, right = 0, bottom = 0;                           // fractions 0..0.45 of the source
    bool operator==(const CropSettings&) const = default; };

class Player {
public:
    using Handler = std::function<void(PlayerEvent, const std::wstring& text)>;

    Player();
    ~Player();                              // shuts the engine down; must not hang the UI for more than 2 s

    // notifyWnd receives notifyMsg (posted) whenever pump() has work. videoHost: in Window the engine's window goes in there.
    void start(HWND videoHost, HWND notifyWnd, UINT notifyMsg, Handler handler, const std::wstring& logFile = L"", Drawing = Drawing::Window);
    void pump();                            // drains engine events, updates state(), calls the handler
    const PlayerState& state() const;

    // Composition needs Direct3D 11 and an SDR monitor. Where it cannot be had, or its output is lost later, the player goes on with
    // Window by itself, and stays with it. PictureChanged tells.
    Drawing drawing() const;
    IDXGISwapChain* picture() const;        // Composition: what the engine draws into, valid until PictureChanged. Null: there is none
    SIZE pictureSize() const;               // that it has now. To be asked here, for the engine may be changing it on its own thread
    void setPictureSize(SIZE px);           // Composition: the one it shall have, also before start(). The newest wins; an empty one is ignored
    void screenChanged();                   // the window is on another monitor, or that one has changed: it may run in HDR now

    // Local or network-share files only; anything with "://" and device paths end in FileFailed.
    void load(const std::wstring& path);    // replaces the current file, keeps the last frame until the new one shows, unpauses
    void stop();
    void setPaused(bool);
    void seek(double seconds, bool exact);  // stays where it is if the file is not seekable, and reports that as PlaybackRestart
    void frameStep(bool forward);           // pauses; nothing happens in a file without a picture
    void setSpeed(double);
    void setLoopFile(bool);
    void setAbLoop(std::optional<double> a, std::optional<double> b);

    void setAudio(const AudioSettings&);    // volume, boost and equalizer; installs the chain once needed and then updates it live
    void setMuted(bool);

    void selectTrack(TrackType, int id);    // id 0 = off. For this file; only subtitles stay off for the next ones too.
    void addSubtitle(const std::wstring& path);   // checks it, then selects it or sends a Message why not
    void setSubtitleDelay(double seconds);
    void setSubtitleScale(double);          // 0.5..2.5

    void setPicture(const PictureSettings&);
    void setRotation(int degrees);          // 0, 90, 180, 270
    void setMirror(bool horizontal, bool vertical);   // as seen on screen, whatever the rotation
    void setCrop(const CropSettings&);
    void setAspect(const std::string&);     // "" = original, "16:9", "4:3", "2.35:1", "1:1"
    void resetPerFileSettings();            // rotation, mirror, crop, aspect, A-B, subtitle delay, speed

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace atom
