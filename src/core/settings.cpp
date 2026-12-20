#include "core/settings.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>
#include <string_view>

#include "core/version.h"

namespace atom {

namespace {

constexpr LONGLONG kMaxFileBytes = 1 << 20;
constexpr int kMaxCoordinate = 100000;

// ---- text ----

std::string_view trim(std::string_view text) {
    const size_t first = text.find_first_not_of(" \t\r");
    return first == text.npos ? std::string_view() : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

// Calls use(part) for each part between separators.
template <class Use>
void split(std::string_view text, char separator, Use use) {
    for (size_t start = 0; start <= text.size();) {
        const size_t end = std::min(text.find(separator, start), text.size());
        use(trim(text.substr(start, end - start)));
        start = end + 1;
    }
}

template <class Number>
std::optional<Number> parseNumber(std::string_view text) {
    Number value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size() ? std::optional(value) : std::nullopt;
}

template <class Number>
void readNumber(std::string_view text, Number lowest, Number highest, Number& out) {
    const auto value = parseNumber<Number>(text);
    if (value && *value >= lowest && *value <= highest) out = *value;   // false for NaN
}

void readBool(std::string_view text, bool& out) {
    if (text == "1") out = true;
    else if (text == "0") out = false;
}

void readBands(std::string_view text, std::array<double, kEqBands>& out) {
    std::array<double, kEqBands> bands{};
    size_t count = 0;
    bool good = true;
    split(text, ',', [&](std::string_view part) {
        const auto value = parseNumber<double>(part);
        if (count < bands.size() && value && std::abs(*value) <= kEqRangeDb) bands[count++] = *value;
        else good = false;
    });
    if (good && count == bands.size()) out = bands;
}

void readValue(Settings& s, std::string_view key, std::string_view value) {
    AudioSettings& audio = s.audio;
    if (key == "audio.volume") { readNumber(value, 0, INT_MAX, audio.volume); audio.volume = std::min(audio.volume, 100); }
    else if (key == "audio.equalizer") readBool(value, audio.eqEnabled);
    else if (key == "audio.preamp") readNumber(value, -kEqRangeDb, kEqRangeDb, audio.preampDb);
    else if (key == "audio.bands") readBands(value, audio.bandsDb);
    else if (key == "window.x") readNumber(value, -kMaxCoordinate, kMaxCoordinate, s.windowX);
    else if (key == "window.y") readNumber(value, -kMaxCoordinate, kMaxCoordinate, s.windowY);
    else if (key == "window.width") readNumber(value, 0, kMaxCoordinate, s.windowW);
    else if (key == "window.height") readNumber(value, 0, kMaxCoordinate, s.windowH);
    else if (key == "window.maximized") readBool(value, s.maximized);
    else if (key == "updates.auto") readBool(value, s.autoUpdate);
    else if (key == "updates.last_check") readNumber(value, int64_t{0}, INT64_MAX, s.lastUpdateCheck);
    else if (key == "updates.failed_update") { if (parseVersion(value)) s.failedUpdate = value; }
    else if (key == "updates.failed_update_count") readNumber(value, 0, 1000, s.failedUpdateCount);
}

std::string number(double value) {
    char buffer[32];
    return {buffer, std::to_chars(buffer, buffer + sizeof buffer, value).ptr};
}

std::string writeBands(const std::array<double, kEqBands>& bands) {
    std::string out;
    for (const double gain : bands) {
        if (!out.empty()) out += ',';
        out += number(gain);
    }
    return out;
}

// ---- files ----

class File {
public:
    File(const std::wstring& path, DWORD access, DWORD share, DWORD disposition)
        : handle_(CreateFileW(path.c_str(), access, share, nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr)) {}
    ~File() { if (*this) CloseHandle(handle_); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    explicit operator bool() const { return handle_ != INVALID_HANDLE_VALUE; }
    HANDLE get() const { return handle_; }
private:
    HANDLE handle_;
};

bool writeWhole(const std::wstring& path, const std::string& text) {
    const File file(path, GENERIC_WRITE, 0, CREATE_ALWAYS);
    DWORD written = 0;
    return file && WriteFile(file.get(), text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
           written == text.size() && FlushFileBuffers(file.get());
}

void createFolder(const std::wstring& folder) { SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr); }

std::wstring knownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::wstring folder;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path))) {
        folder = path;
    } else {
        wchar_t temp[MAX_PATH + 1]{};
        GetTempPathW(MAX_PATH, temp);
        folder = temp;
    }
    CoTaskMemFree(path);
    return folder + L"\\Atom Player";
}

std::wstring& dataRoot() {
    static std::wstring root;
    return root;
}

std::wstring dataFolder(REFKNOWNFOLDERID id) {
    std::wstring folder = dataRoot().empty() ? knownFolder(id) : dataRoot();
    createFolder(folder);
    return folder;
}

}  // namespace

Settings parseSettings(const std::string& ini) {
    Settings settings;
    std::string section;
    split(std::string_view(ini).substr(ini.starts_with("\xEF\xBB\xBF") ? 3 : 0), '\n', [&](std::string_view line) {
        if (line.starts_with('[') && line.ends_with(']')) {
            section = trim(line.substr(1, line.size() - 2));
        } else if (const size_t equals = line.find('='); equals != line.npos) {
            readValue(settings, section + "." + std::string(trim(line.substr(0, equals))), trim(line.substr(equals + 1)));
        }
    });
    return settings;
}

std::string writeSettings(const Settings& s) {
    std::string out;
    const auto line = [&out](const char* key, const std::string& value) { out.append(key).append("=").append(value).append("\r\n"); };
    const auto flag = [](bool on) { return std::string(on ? "1" : "0"); };

    out += "[audio]\r\n";
    line("volume", std::to_string(s.audio.volume));
    line("equalizer", flag(s.audio.eqEnabled));
    line("preamp", number(s.audio.preampDb));
    line("bands", writeBands(s.audio.bandsDb));

    out += "\r\n[window]\r\n";
    if (s.windowX != INT_MIN && s.windowY != INT_MIN) {
        line("x", std::to_string(s.windowX));
        line("y", std::to_string(s.windowY));
    }
    line("width", std::to_string(s.windowW));
    line("height", std::to_string(s.windowH));
    line("maximized", flag(s.maximized));

    out += "\r\n[updates]\r\n";
    line("auto", flag(s.autoUpdate));
    line("last_check", std::to_string(s.lastUpdateCheck));
    line("failed_update", s.failedUpdate);
    line("failed_update_count", std::to_string(s.failedUpdateCount));
    return out;
}

Settings loadSettings(const std::wstring& file) {
    const File in(file, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING);
    LARGE_INTEGER size{};
    if (!in || !GetFileSizeEx(in.get(), &size) || size.QuadPart > kMaxFileBytes) return {};
    std::string text(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    if (!ReadFile(in.get(), text.data(), static_cast<DWORD>(text.size()), &read, nullptr)) return {};
    text.resize(read);
    return parseSettings(text);
}

bool saveSettings(const std::wstring& file, const Settings& settings) {
    // Own name per process: two windows may close at the same moment.
    const std::wstring temp = file + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    if (writeWhole(temp, writeSettings(settings)) &&
        MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(temp.c_str());
    return false;
}

void setDataRoot(const std::wstring& folder) {
    std::wstring full(GetFullPathNameW(folder.c_str(), 0, nullptr, nullptr), L'\0');
    full.resize(GetFullPathNameW(folder.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr));
    while (full.size() > 3 && full.back() == L'\\') full.pop_back();
    dataRoot() = std::move(full);
}

std::wstring settingsFile() { return dataFolder(FOLDERID_RoamingAppData) + L"\\settings.ini"; }
std::wstring localDataFolder() { return dataFolder(FOLDERID_LocalAppData); }

}  // namespace atom
