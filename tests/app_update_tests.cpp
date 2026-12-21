// Part of app_tests: what the App does about an update. A copy of this program plays the setup and writes down how it was
// called; nothing is ever installed, and the pretended registry is thrown away.
#include "app/commands.h"
#include "app_stage.h"
#include "check.h"
#include "core/sha256.h"
#include "signing.h"

using namespace atom;
using stage::Stage;
namespace fs = std::filesystem;
using Step = UpdateStatus::Stage;

namespace {

constexpr wchar_t kRecordVariable[] = L"ATOM_TEST_RECORD";

fs::path ownFile() {
    wchar_t path[1024];
    return std::wstring(path, GetModuleFileNameW(nullptr, path, 1024));
}

std::string contentOf(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// While it exists, this program finds in the registry that it is the installed one, or that another copy is.
class Registry {
public:
    explicit Registry(const fs::path& installFolder) {
        RegCreateKeyExW(HKEY_CURRENT_USER, kPretended, 0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &key_, nullptr);
        const std::wstring folder = installFolder.wstring();
        HKEY choices = nullptr;
        RegCreateKeyExW(key_, L"Software\\AtomPlayer", 0, nullptr, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &choices, nullptr);
        RegSetValueExW(choices, L"InstallFolder", 0, REG_SZ, reinterpret_cast<const BYTE*>(folder.c_str()), static_cast<DWORD>((folder.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(choices);
        CHECK(RegOverridePredefKey(HKEY_CURRENT_USER, key_) == ERROR_SUCCESS);
    }
    ~Registry() {
        RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
        RegCloseKey(key_);
        CHECK(RegDeleteTreeW(HKEY_CURRENT_USER, kPretended) == ERROR_SUCCESS);
    }
private:
    static constexpr wchar_t kPretended[] = L"Software\\AtomPlayerAppTests";
    HKEY key_ = nullptr;
};

// A genuine update that an earlier run has downloaded, and a player that has just started.
class Update {
public:
    const std::string version = [] { Version v = appVersion(); ++v.patch; return toString(v); }();

    explicit Update(Settings settings = {}) {
        clean();
        fs::create_directories(folder_);
        const std::string image = contentOf(ownFile());
        Sha256 hash;
        Sha256Digest digest{};
        hash.add(image.data(), image.size());
        hash.finish(digest);
        std::ofstream(setup, std::ios::binary) << image;
        std::ofstream(folder_ / manifestFileName(*parseVersion(version)), std::ios::binary) << key().signManifest(test::manifestText(version, image.size(), toHex(digest)));
        SetEnvironmentVariableW(kRecordVariable, record_.c_str());
        if (settings.failedUpdateCount) settings.failedUpdate = version;
        CHECK(saveSettings(settingsFile(), settings));
        Stage::updateKeys = {&key().publicKey, 1};
    }
    ~Update() {
        Stage::updateKeys = {};
        SetEnvironmentVariableW(kRecordVariable, nullptr);
        clean();
    }

    // The command lines; waits for as many as expected, and a little for more.
    std::vector<std::string> launches(size_t expected) const {
        std::vector<std::string> lines;
        for (int i = 0; i < 200; ++i) {
            std::ifstream file(record_);
            lines.clear();
            for (std::string line; std::getline(file, line);) lines.push_back(line);
            if (lines.size() >= expected && i >= 12) break;
            Sleep(25);
        }
        return lines;
    }

    const fs::path folder_ = stage::scratch() / "data" / "updates", record_ = stage::scratch() / "launches.txt";
    const fs::path setup = folder_ / setupFileName(*parseVersion(version));
private:
    static const test::SigningKey& key() { static const test::SigningKey k; return k; }
    void clean() const {                        // the setup may still be ending
        std::error_code error;
        fs::remove(record_, error);
        fs::remove(settingsFile(), error);
        for (int i = 0; i < 100 && fs::exists(folder_); ++i, Sleep(25)) fs::remove_all(folder_, error);
    }
};

struct Host : CommandHost {
    int quits = 0;
    HWND dialogOwner() override { return nullptr; }
    void toggleFullscreen() override {}
    void toggleLibrary() override {}
    void focusSearch() override {}
    void escape() override {}
    void toggleVideoEffects() override {}
    void toggleAudioEffects() override {}
    void showAbout() override {}
    void quit() override { ++quits; }
};

bool reaches(Stage& s, Step step) { return s.wait([&] { return s.app.updater().status().stage == step; }); }

}  // namespace

// For main(): this is the copy that plays the setup.
bool actAsSetup() {
    wchar_t record[1024];
    const DWORD length = GetEnvironmentVariableW(kRecordVariable, record, 1024);
    const std::string line = toUtf8(GetCommandLineW()) + "\n";
    if (!length || line.find(" /S ") == line.npos) return false;
    const HANDLE file = CreateFileW(record, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
    DWORD written = 0;
    WriteFile(file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    CloseHandle(file);
    return true;
}

TEST(an_update_is_installed_after_the_player) {
    const Update update;
    const Registry installed(ownFile().parent_path());
    Stage s;
    REQUIRE(reaches(s, Step::Ready));
    CHECK(update.launches(0).empty());
    s.shutDown();
    const auto launches = update.launches(1);
    REQUIRE(launches.size() == 1);
    CHECK(launches[0].ends_with(" /S /UPDATE"));
}

TEST(a_click_restarts_into_the_update) {
    Settings manual;
    manual.autoUpdate = false;
    const Update update(manual);
    const Registry installed(ownFile().parent_path());
    Stage s;
    Host host;
    REQUIRE(reaches(s, Step::Ready));
    runCommand(Cmd::InstallUpdate, s.app, host);
    CHECK_EQ(host.quits, 1);
    s.shutDown();
    const auto launches = update.launches(1);
    REQUIRE(launches.size() == 1);
    CHECK(launches[0].ends_with(" /S /UPDATE /RELAUNCH"));
}

TEST(without_automatic_updates_nothing_is_installed_unasked) {
    const Update update;
    const Registry installed(ownFile().parent_path());
    Stage s;
    REQUIRE(reaches(s, Step::Ready));
    s.app.setAutoUpdate(false);
    s.shutDown();
    CHECK(update.launches(0).empty());
}

TEST(an_update_that_was_asked_for_is_installed) {
    Settings manual;
    manual.autoUpdate = false;
    manual.failedUpdateCount = 2;                               // so it is only offered again
    const Update update(manual);
    const Registry installed(ownFile().parent_path());
    Stage s;
    Host host;
    REQUIRE(reaches(s, Step::Available));
    runCommand(Cmd::InstallUpdate, s.app, host);                // "Download"
    CHECK(reaches(s, Step::Ready));
    CHECK_EQ(host.quits, 0);
    s.shutDown();
    CHECK_EQ(update.launches(1).size(), size_t{1});
}

TEST(a_damaged_update_does_not_close_the_player) {
    const Update update;
    const Registry installed(ownFile().parent_path());
    Stage s;
    Host host;
    REQUIRE(reaches(s, Step::Ready));
    s.mark();
    CHECK(fs::remove(update.setup));
    runCommand(Cmd::InstallUpdate, s.app, host);
    CHECK_EQ(host.quits, 0);
    CHECK((s.all & (kNotice | kUpdates)) == (kNotice | kUpdates));
    CHECK(!s.app.notice().empty());
    CHECK_EQ(s.app.updater().status().stage, Step::Failed);
}

TEST(a_copy_that_is_not_installed_only_tells) {
    const Update update;
    const Registry another(stage::scratch());                   // the installed one is somewhere else
    Stage s;
    Host host;
    CHECK(!s.wait([&] { return s.app.updater().status().stage == Step::Ready; }, 4500));
    const_cast<UpdateStatus&>(s.app.updater().status()) = {.stage = Step::Available, .newVersion = update.version};
    s.mark();
    runCommand(Cmd::InstallUpdate, s.app, host);
    CHECK_EQ(host.quits, 0);
    CHECK(s.all & kNotice);
    CHECK(s.app.notice().find(L"not installed") != std::wstring::npos);
    CHECK(s.app.notice().find(L"github.com/Dark4pooria/Atom-player/releases") != std::wstring::npos);
    CHECK(!s.wait([&] { return s.app.updater().status().stage != Step::Available; }, 1000));
    s.shutDown();
    CHECK(update.launches(0).empty());
}
