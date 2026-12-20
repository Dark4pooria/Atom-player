// Finds, downloads and starts signed updates of Atom Player. One worker thread below normal priority, WinHTTP only.
// UI-thread API; results arrive as a posted message, then pump().
#pragma once
#include <windows.h>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include "core/release_feed.h"
#include "core/settings.h"
#include "core/update_manifest.h"

namespace atom {

struct UpdateStatus {
    enum class Stage { Idle, Checking, UpToDate, Available, Downloading, Ready, Failed } stage = Stage::Idle;
    std::string newVersion;
    double progress = 0;            // of the running download
    std::wstring message;           // plain sentence for the user, set when a manual check finishes
};

class Updater {
public:
    Updater(); ~Updater();          // cancels a download, returns quickly
    void onlyTell();                // before start(), in a copy that is not the installed one: no setup is fetched or started
    // testFeed: http://127.0.0.1 address instead of GitHub; signatures are needed all the same.
    // keys: the built-in ones (update_keys.h); tests pass their own.
    void start(HWND notifyWnd, UINT notifyMsg, Settings* settings, std::function<void()> onChange,
               const std::wstring& testFeed = L"", std::span<const PublicKey> keys = {});
    void pump();
    const UpdateStatus& status() const;
    void checkNow();                // manual: ignores the interval and the battery rule
    void download();                // when automatic updates are off
    // Verifies the stored setup once more and launches it. Call right before exiting. False: nothing ready or not genuine.
    bool launchInstaller(bool relaunch);
private:
    struct Impl; std::unique_ptr<Impl> impl_;
};

}  // namespace atom
