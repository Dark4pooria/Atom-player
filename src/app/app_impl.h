// The inside of App, shared by its source files.
#pragma once
#include <map>
#include "app/app.h"
#include "app/path_opener.h"

namespace atom {

struct App::Impl {
    Impl();

    // The engine's news (app.cpp)
    void handle(PlayerEvent, const std::wstring& text);
    void engineFailed(const std::wstring& reason);
    void fileLoaded();
    void fileFailed(const std::wstring& reason);
    void started();                             // the first frame of a file is on screen
    void ended();
    void moved();
    void stateChanged();

    // New versions (app_updates.cpp)
    void startUpdater(HWND, UINT msg, const std::wstring& testFeed, std::span<const PublicKey> testKeys);
    void updateChanged();
    void installWaitingUpdate();

    // Files (app.cpp)
    void add(PathOpener::Found);
    void addSubtitles(const std::vector<std::wstring>& paths);
    void choose(size_t index, uint32_t alsoChanged = 0);        // the user wants this one
    void play(size_t index, uint32_t alsoChanged = 0);
    void stop(uint32_t alsoChanged = 0);
    void playOrStop(std::optional<size_t>);
    void startPlaylist();
    void resetFile();
    uint32_t currentId() const { return playlist.at(playlist.current()).id; }
    bool stopped() const { return file == File::None && !opener.playWaits(); }

    // Moving through a file (app_playback.cpp)
    SeekRange range() const;
    void send(const std::optional<SeekCommand>&);
    void moveTo(double seconds, bool dragging = false);
    void skip(double seconds);
    double lag() const;                         // so many seconds the engine may be behind with its position
    bool refusesJumps();                        // the file has no times: says so once
    bool atLastFrame() const;                   // and staying there
    bool jumpedToEnd() const;                   // the end came by a skip, not by playing
    void forgetRepeatedJump();                  // the engine has gone back since and starts over: the next end counts again
    void applyLoop();
    void enterLoop(bool dragging);
    void logVolume() const;

    void notify(uint32_t changes);
    bool setMessage(Message::Kind, std::wstring text, std::wstring detail = {}, int ms = kSayMs);   // false: nothing is open, so nobody is told
    void say(Message::Kind, std::wstring text, int ms = kSayMs);                                // over the picture
    void announce(const std::wstring& text);                                                    // in a window
    void keepSettings();                        // saves them a little later
    void saveSettings();
    const PlayerState& state() const { return player->state(); }

    static constexpr int kSayMs = 1200, kWarnMs = 2500;

    std::unique_ptr<Player> player = std::make_unique<Player>();        // a new idle one after shutdown()
    Updater updater;
    Settings settings;
    Playlist playlist;
    SeekController seeker;
    AbLoop loop;
    VideoEffects effects;
    PathOpener opener;
    std::map<uint32_t, std::vector<std::wstring>> subtitlesOf;          // files that came together with an item

    enum class File { None, Opening, Open } file = File::None;          // Open: its first frame is on screen
    // What the user wants. The engine's own state follows a moment later.
    bool paused = false, muted = false;
    double speed = 1;
    std::optional<int> subtitle;                // chosen since the list of tracks last changed
    double earlySkip = 0;                       // skips that came while the file was looked up or opening
    std::optional<double> lastJump;             // where the last skip or click in this file went
    bool saidUnskippable = false;               // that this file cannot be skipped in

    struct { double sum = 0, atMs = -1e9; } burst;                      // the skips that the message adds up
    std::wstring skipped;                       // name of the last file that failed since the user chose
    int skippedCount = 0;
    double openedAtMs = 0;
    size_t emptyFiles = 0;                      // in a row, that ended as soon as they began

    bool installed = false;                     // else this is a copy that no update replaces
    bool updateWanted = false;                  // the user asked for it, also without automatic updates
    bool setupRuns = false;

    bool pumping = false;                       // the engine's news are being handled
    PlayerState seen;                           // when the listeners were last told
    std::wstring engineProblem, notice, updateMessage;
    Message message;
    std::string savedSettings;
    std::optional<double> saveAtMs;
    double positionLoggedMs = -1e9;
    std::vector<std::pair<int, std::function<void(uint32_t)>>> listeners;
    int lastListener = 0;
};

std::wstring withSign(long value);              // "+10", "−10"
std::string seconds(double);                    // for the log: "52.500"

}  // namespace atom
