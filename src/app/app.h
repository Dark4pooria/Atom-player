// The player's brain: playlist, seeking, loop, audio and effects. Knows nothing about windows or drawing.
// UI parts call its actions and listen for changes. UI thread only.
#pragma once
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include "app/message.h"
#include "core/ab_loop.h"
#include "core/playlist.h"
#include "core/seek.h"
#include "core/settings.h"
#include "engine/player.h"
#include "engine/updater.h"

namespace atom {

enum Change : uint32_t {
    kPlayback = 1, kPosition = 2, kPlaylist = 4, kCurrent = 8, kVolume = 16, kLoop = 32, kRepeat = 64,
    kEffects = 128, kTracks = 256, kUpdates = 512, kNotice = 1024, kMessage = 2048, kPictureChain = 4096, kAll = 0xFFFFFFFF,
};

struct VideoEffects {
    PictureSettings picture;                 // whole session
    int rotation = 0; bool mirrorH = false, mirrorV = false; CropSettings crop; std::string aspect;   // per file
    double subtitleDelay = 0;                // per file
    double subtitleScale = 1.0;              // whole session
};

class App {
public:
    App(); ~App();
    // picture: the size of the picture in Composition, as setPictureSize() would say it.
    void start(HWND videoHost, HWND notifyWnd, UINT playerMsg, UINT updaterMsg, const std::wstring& testFeed,
               std::span<const PublicKey> testKeys = {}, Drawing = Drawing::Window, SIZE picture = {});     // see Updater::start and Player::start
    void onPlayerMessage();  void onUpdaterMessage();
    void onTimer();                          // the owner calls this when nextTimerMs() passes
    std::optional<double> nextTimerMs() const;   // absolute, log::nowMs() clock; the owner arms one WM_TIMER for it
    void shutdown();                         // saves settings, stops the engine, starts a pending update unless updates are off

    int subscribe(std::function<void(uint32_t changes)>);  void unsubscribe(int);

    // Files
    enum class Open { PlayNow, Append };     // PlayNow: append, then play the first new item
    // Folders expand; subtitles attach to the current video, or to the first new one when they come together. The files go in
    // front of the item at `before`. Whatever takes the disk longer than a moment joins the playlist later.
    void openPaths(const std::vector<std::wstring>& paths, Open, size_t before = Playlist::npos);
    void playIndex(size_t);
    void removeItems(std::vector<size_t>);  void moveItems(std::vector<size_t>, size_t before);  void clearPlaylist();

    // Playback
    void togglePlay();                       // stopped: starts the playlist; held at the end: goes on to the next file
    void stop();  void next();  void previous();
    void skip(double seconds);               // the arrow keys
    void seekFraction(double fraction, bool dragging);
    void frameStep(bool forward);  void changeSpeed(int direction);  void setSpeed(double);
    void cycleRepeat();  void setRepeat(RepeatMode);
    void pressAb();  void clearAb();  void dragMarker(bool isA, double fraction);

    // Sound
    void setVolume(int percent);  void changeVolume(int delta);  void toggleMute();
    void setAudio(const AudioSettings&);

    // Picture and subtitles
    void setEffects(const VideoEffects&);  void rotateBy(int degrees);  void resetPicture();  void resetGeometry();
    void addSubtitle(const std::wstring& path);
    void addSubtitles(uint32_t video, const std::vector<std::wstring>& paths);      // only while this item of the playlist plays
    void selectTrack(TrackType, int id);  void cycleSubtitle();  void nudgeSubtitle(double seconds);

    // The way to the screen, see Player. kPictureChain: one of these has changed, also when nothing is open.
    Drawing drawing() const;  IDXGISwapChain* pictureChain() const;  SIZE pictureSize() const;
    void setPictureSize(SIZE px);  void screenChanged();

    // Read side
    const PlayerState& player() const;  const Playlist& playlist() const;  const AbLoop& loop() const;
    const AudioSettings& audio() const;  bool muted() const;  const VideoEffects& effects() const;
    double displayPosition() const;          // follows taps and drags at once
    bool stopped() const;                    // nothing is open or about to open: show the library
    std::wstring title() const;              // current title, or "Atom Player"
    const std::wstring& notice() const;      // the latest sentence for the user that belongs in a window of its own (kNotice)
    const Message& message() const;          // the latest one about what a key or a click has done (kMessage). None come while nothing is open
    Settings& settings();  Updater& updater();
    const Settings& settings() const;  const Updater& updater() const;
    void setAutoUpdate(bool);
    bool installUpdate();                    // the user wants it: downloads or starts it. True: close now, the setup waits for that
private:
    struct Impl; std::unique_ptr<Impl> impl_;
};

}  // namespace atom
