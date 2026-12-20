// Small INI file at %APPDATA%\Atom Player\settings.ini. Holds nothing about opened files.
#pragma once
#include <climits>
#include <cstdint>
#include <string>
#include <vector>
#include "core/audio_chain.h"

namespace atom {
struct Settings {
    AudioSettings audio;                    // volume is capped at 100 when loaded
    int windowX = INT_MIN, windowY = INT_MIN, windowW = 0, windowH = 0;   // physical px, 0 = use default
    bool maximized = false;
    bool autoUpdate = true;
    int64_t lastUpdateCheck = 0;                         // unix seconds
    std::string failedUpdate; int failedUpdateCount = 0; // app version whose setup failed
};
Settings parseSettings(const std::string& ini);         // tolerant: bad or missing values keep defaults
std::string writeSettings(const Settings&);
Settings loadSettings(const std::wstring& file);
bool saveSettings(const std::wstring& file, const Settings&);   // atomic: temp file + replace

// Folders, created on demand. --data-dir moves all of them (tests).
void setDataRoot(const std::wstring& folder);
std::wstring settingsFile();        // %APPDATA%\Atom Player\settings.ini
std::wstring localDataFolder();     // %LOCALAPPDATA%\Atom Player   (updates, cache)
}  // namespace atom
