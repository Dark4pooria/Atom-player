// The real setup windows on a pretend user: private registry, scratch folders, small programs. Never takes the focus.
//   setup_preview --test [name]                       behaviour checks with synthetic input
//   setup_preview --shot <folder> [--scale <1.5>]     saves a picture of every page
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include "capture.h"
#include "check.h"
#include "core/hardening.h"
#include "core/settings.h"
#include "setup/command_line.h"
#include "setup/files.h"
#include "setup/install_window.h"
#include "setup/locations.h"
#include "setup/payload.h"
#include "setup/protection.h"
#include "setup/remove_window.h"
#include "setup/silent.h"
#include "ui/internal.h"

namespace fs = std::filesystem;
using namespace atom;
using namespace atom::setup;

namespace {

std::wstring ownPath() {
    wchar_t path[1024];
    return std::wstring(path, GetModuleFileNameW(nullptr, path, ARRAYSIZE(path)));
}

fs::path scratchRoot() {
    static const fs::path root = fs::temp_directory_path() / ("atom-setup-preview-" + std::to_string(GetCurrentProcessId()));
    return root;
}

fs::path tempFolder() { return scratchRoot() / L"temp"; }           // %TEMP% while the tests run

// A fresh pretend user.
class Sandbox {
public:
    Sandbox() : root(scratchRoot() / std::to_string(++count) / L"Users" / L"Sam"), programs(root / L"AppData" / L"Local" / L"Programs") {
        fs::create_directories(root / L"Desktop");
        if (RegLoadAppKeyW((root / L"registry.dat").c_str(), &registry, KEY_ALL_ACCESS, REG_PROCESS_APPKEY, 0)) test::fail(__FILE__, __LINE__, "no private registry");
        usePrograms(programs.wstring());
        setDataRoot((root / L"data").wstring());
    }
    ~Sandbox() { RegCloseKey(registry); }
    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;

    void usePrograms(const std::wstring& folder) const {
        replaceLocations({.registry = registry, .programs = folder, .startMenu = (root / L"Start menu").wstring(), .desktop = (root / L"Desktop").wstring(),
                          .profile = root.wstring(), .user = currentUser(), .tellExplorer = false, .closeTimeoutMs = 1500});
    }
    void pretendVersion(const wchar_t* version) const {
        RegSetKeyValueW(registry, L"Software\\AtomPlayer", L"Version", REG_SZ, version, static_cast<DWORD>((wcslen(version) + 1) * sizeof(wchar_t)));
    }
    fs::path app() const { return programs / L"Atom Player"; }
    bool isInstalled() const { return fs::exists(app() / L"AtomPlayer.exe"); }
    bool hasDesktopLink() const { return fs::exists(root / L"Desktop" / L"Atom Player.lnk"); }
    bool hasStartLink() const { return fs::exists(root / L"Start menu" / L"Atom Player.lnk"); }

    const fs::path root, programs;
    HKEY registry = nullptr;
private:
    static inline int count = 0;
};

// The real engine when it is there, so that unpacking takes as long as it really does. Both programs are copies of this one.
const std::vector<uint8_t>& samplePayload() {
    static const std::vector<uint8_t> payload = [] {
        const fs::path in = scratchRoot() / L"in", out = scratchRoot() / L"payload.bin", engine = fs::path(ATOM_ROOT) / L"third_party/mpv/libmpv-2.dll";
        fs::create_directories(in / L"engine");
        fs::copy_file(ownPath(), in / L"AtomPlayer.exe");
        fs::copy_file(ownPath(), in / L"Uninstall.exe");
        fs::copy_file(fs::exists(engine) ? engine : fs::path(ownPath()), in / L"engine" / L"libmpv-2.dll");
        std::string error;
        if (!writePayload(in.wstring(), out.wstring(), error)) test::fail(__FILE__, __LINE__, "pack: " + error);
        return readFile(out.wstring()).value_or(std::vector<uint8_t>());
    }();
    return payload;
}

void handleMessages() {
    for (MSG msg; PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE);) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

bool waitFor(const std::function<bool()>& reached, int ms = 10'000) {
    const ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        handleMessages();
        if (reached()) return true;
        if (GetTickCount64() >= end) return false;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
    }
}

// Looks at a window from outside: its title names the page, keys and clicks arrive as messages.
class Visitor {
public:
    explicit Visitor(SetupWindow& w) : window(w) {
        CHECK(window.open(SW_SHOWNOACTIVATE));
        SendMessageW(window.hwnd(), WM_NCACTIVATE, TRUE, 0);
    }
    bool shows(const std::wstring& headline) const {
        wchar_t title[200];
        return GetWindowTextW(window.hwnd(), title, ARRAYSIZE(title)) && std::wstring(title).ends_with(L"\u2013 " + headline);
    }
    bool reaches(const std::wstring& headline) const { return waitFor([&] { return shows(headline); }); }
    void key(WPARAM vk, LPARAM flags = 0) const { SendMessageW(window.hwnd(), WM_KEYDOWN, vk, 1 | flags); }
    void click(float x, float y) const {
        const LPARAM at = MAKELPARAM(std::lround(x * window.scale()), std::lround(y * window.scale()));
        for (const UINT message : {WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP}) SendMessageW(window.hwnd(), message, 0, at);
    }
    void point(float x, float y) const { SendMessageW(window.hwnd(), WM_MOUSEMOVE, 0, MAKELPARAM(std::lround(x * window.scale()), std::lround(y * window.scale()))); }
    bool isClosed() const { return !window.hwnd(); }
    SetupWindow& window;
};

const std::wstring kAsk = L"Atom Player", kInstalling = L"Installing Atom Player", kReady = L"Atom Player is ready.";

void installFirst(const CommandLine& line = {}) {
    CHECK_EQ(installSilently(line, samplePayload()), 0);
}

}  // namespace

// ---- behaviour -------------------------------------------------------------------------------------------------

TEST(command_line) {
    const auto parse = [](const wchar_t* text) { return parseCommandLine(text); };
    CHECK(!parse(L"").silent && !parse(L"").update && !parse(L"").relaunch && parse(L"").folder.empty());
    const CommandLine all = parse(L" /S  /update /RELAUNCH /D=C:\\My player\\x /S ");
    CHECK(all.silent && all.update && all.relaunch);
    CHECK_EQ(all.folder, std::wstring(L"C:\\My player\\x /S"));                   // the rest of the line belongs to the folder
    CHECK_EQ(parse(L"/D=\"C:\\My player\"").folder, std::wstring(L"C:\\My player"));
    CHECK(!parse(L"/SILENT -S /x").silent);
    CHECK_EQ(parse(L"/SD=C:\\x").folder, std::wstring());
}

TEST(long_paths_are_shortened_in_the_middle) {
    const std::wstring path = L"C:\\Users\\Sam\\AppData\\Local\\Programs\\Atom Player";
    CHECK_EQ(shortPath(path, 1000), path);
    CHECK_EQ(shortPath(path, ui::measureText(path, ui::TextStyle::Body) - 5), std::wstring(L"C:\\\u2026\\Sam\\AppData\\Local\\Programs\\Atom Player"));
    CHECK_EQ(shortPath(path, 1), std::wstring(L"C:\\\u2026\\Atom Player"));
}

TEST(enter_installs_and_escape_closes) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    CHECK(v.shows(kAsk));
    v.key(VK_RETURN);
    CHECK(v.shows(kInstalling));
    CHECK(v.reaches(kReady));
    CHECK(box.isInstalled() && box.hasDesktopLink() && box.hasStartLink());
    v.key(VK_ESCAPE);
    CHECK(v.isClosed());
}

TEST(tab_and_space_change_the_choices) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_TAB);                                         // shows where the keyboard is: Install
    v.key(VK_TAB);                                         // Change
    v.key(VK_TAB);                                         // Desktop shortcut
    v.key(VK_SPACE);
    v.key(VK_TAB);                                         // Start menu shortcut
    v.key(VK_SPACE);
    v.key(VK_SPACE);
    v.key(VK_TAB);                                         // Show in Open with
    v.key(VK_SPACE);
    v.key(VK_RETURN);                                      // on a checkbox: the main button
    CHECK(v.reaches(kReady));
    CHECK(box.isInstalled() && !box.hasDesktopLink() && box.hasStartLink());
    CHECK(!findExisting().options.openWith);
}

TEST(held_enter_presses_one_button_only) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_RETURN);
    for (int i = 0; i < 300 && !v.shows(kReady); ++i) {
        v.key(VK_RETURN, 1 << 30);
        test::pump(10);
    }
    CHECK(v.shows(kReady));
}

TEST(second_enter_does_not_cancel) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_TAB);
    v.key(VK_RETURN);
    v.key(VK_RETURN);
    v.key(VK_SPACE);
    CHECK(v.reaches(kReady));
}

TEST(cancel_puts_everything_back) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_RETURN);
    test::pump(250);
    CHECK(v.shows(kInstalling));
    v.key(VK_ESCAPE);
    CHECK(v.reaches(kAsk));
    CHECK(!fs::exists(box.app()) && !box.hasDesktopLink() && !findExisting().found);
    v.key(VK_RETURN);                                      // and it can start again
    CHECK(v.reaches(kReady));
}

TEST(closing_while_working_cancels_and_closes) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_RETURN);
    test::pump(250);
    PostMessageW(window.hwnd(), WM_CLOSE, 0, 0);
    CHECK(waitFor([&] { return v.isClosed(); }));
    CHECK(!fs::exists(box.app()) && !findExisting().found);
}

TEST(red_button_closes) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.click(56, 14);                                       // the grey one does nothing
    CHECK(!v.isClosed() && !IsZoomed(window.hwnd()));
    v.click(16, 14);
    CHECK(v.isClosed());
}

TEST(follows_the_scale_of_the_monitor) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    const RECT larger{0, 0, 1120, 800};
    SendMessageW(window.hwnd(), WM_DPICHANGED, MAKEWPARAM(192, 192), reinterpret_cast<LPARAM>(&larger));
    CHECK_EQ(window.scale(), 2.0f);
    CHECK_EQ(window.size().w, 560.0f);
    v.click(512, 378);                                     // Install, at its new place
    CHECK(v.shows(kInstalling));
    CHECK(v.reaches(kReady));
}

TEST(stays_responsive_while_working) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_RETURN);
    ULONGLONG longest = 0;
    while (!v.shows(kReady)) {
        const ULONGLONG before = GetTickCount64();
        handleMessages();
        longest = std::max(longest, GetTickCount64() - before);
        Sleep(1);
    }
    std::printf("  longest wait for the window: %llu ms\n", longest);
    CHECK(longest < 60);
}

TEST(failure_says_so_and_can_be_tried_again) {
    const Sandbox box;
    fs::create_directories(box.programs.parent_path());
    std::ofstream(box.programs) << "a file where the folder should be";
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_RETURN);
    CHECK(v.reaches(L"Atom Player could not be installed."));
    fs::remove(box.programs);
    v.key(VK_RETURN);
    CHECK(v.reaches(kReady));
    CHECK(box.isInstalled());
}

TEST(shortcut_that_cannot_be_made_is_mentioned) {
    const Sandbox box;
    fs::remove(box.root / L"Desktop");
    std::ofstream(box.root / L"Desktop") << "a file where the folder should be";
    std::wstring error;
    CHECK(install({.folder = box.app().wstring()}, samplePayload(), [](double, const std::wstring&) { return true; }, error));
    std::printf("  remark: %ls\n", error.c_str());
    CHECK(!error.empty());
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_RETURN);
    CHECK(v.reaches(kReady));
}

TEST(second_setup_at_the_same_time_is_refused) {
    const Sandbox box;
    const Handle other(CreateMutexW(nullptr, TRUE, L"Local\\AtomPlayer.Setup"));
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_RETURN);
    CHECK(v.reaches(L"Atom Player could not be installed."));
    CHECK(!box.isInstalled());
}

TEST(unsuitable_folder_cannot_be_installed_into) {
    const Sandbox box;
    InstallWindow window({.folder = L"C:\\Windows\\Atom"}, samplePayload());
    const Visitor v(window);
    v.key(VK_RETURN);
    CHECK(v.shows(kAsk));
}

TEST(update_and_reinstall) {
    const Sandbox box;
    installFirst();
    box.pretendVersion(L"0.9.0");
    {
        InstallWindow window({}, samplePayload());
        const Visitor v(window);
        v.key(VK_RETURN);
        CHECK(v.shows(L"Updating Atom Player"));
        CHECK(v.reaches(kReady));
        CHECK(findExisting().version == appVersion());
    }
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_RETURN);
    CHECK(v.shows(kInstalling));
    CHECK(v.reaches(kReady));
}

TEST(newer_version_is_left_alone) {
    const Sandbox box;
    installFirst();
    box.pretendVersion(L"999.0.0");
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    CHECK(v.shows(L"A newer version is installed."));
    v.key(VK_RETURN);
    CHECK(v.isClosed());
    CHECK_EQ(installSilently({}, samplePayload()), 1);
    CHECK_EQ(installSilently({.update = true}, samplePayload()), 1);
    CHECK(findExisting().version == Version(999, 0, 0));
}

TEST(update_switch_asks_nothing_and_relaunch_starts_the_player) {
    const Sandbox box;
    installFirst();
    fs::remove(box.root / L"Desktop" / L"Atom Player.lnk");
    box.pretendVersion(L"0.9.0");
    InstallWindow window({.update = true, .relaunch = true}, samplePayload());
    const Visitor v(window);
    CHECK(waitFor([&] { return v.isClosed(); }));
    CHECK(findExisting().version == appVersion());
    CHECK(!box.hasDesktopLink());                          // deleted by the user: stays away
    CHECK(waitFor([&] { return fs::exists(box.app() / L"started.txt"); }));
    test::pump(200);
}

TEST(damaged_setup_offers_nothing) {
    const Sandbox box;
    const std::vector<uint8_t> damaged(samplePayload().begin(), samplePayload().begin() + 5000);
    InstallWindow window({}, damaged);
    const Visitor v(window);
    v.key(VK_RETURN);
    CHECK(v.isClosed());
    CHECK_EQ(installSilently({}, damaged), 1);
}

TEST(removing) {
    const Sandbox box;
    installFirst();
    saveSettings(settingsFile(), {});
    RemoveWindow window(box.app().wstring());
    const Visitor v(window);
    CHECK(v.shows(L"Remove Atom Player?"));
    v.key(VK_RETURN);
    CHECK(v.reaches(L"Atom Player was removed."));
    CHECK(!fs::exists(box.app()) && !box.hasDesktopLink() && !box.hasStartLink() && !findExisting().found);
    CHECK(fs::exists(settingsFile()));
}

TEST(removing_with_settings) {
    const Sandbox box;
    installFirst();
    saveSettings(settingsFile(), {});
    RemoveWindow window(box.app().wstring());
    const Visitor v(window);
    v.key(VK_TAB);
    v.key(VK_TAB);                                         // from Remove round to the checkbox
    v.key(VK_SPACE);
    v.key(VK_RETURN);
    CHECK(v.reaches(L"Atom Player was removed."));
    CHECK(!fs::exists(box.root / L"data"));                // nothing is left, not even an empty folder
}

TEST(removing_what_is_not_there) {
    const Sandbox box;
    RemoveWindow window(box.app().wstring());
    const Visitor v(window);
    v.key(VK_RETURN);
    CHECK(v.reaches(L"Atom Player could not be removed."));
    v.key(VK_ESCAPE);
    CHECK(v.isClosed());
    CHECK_EQ(removeSilently(box.app().wstring()), 1);
    CHECK(fs::exists(tempFolder() / L"Atom Player setup.log"));     // the reason, and not in this user's own folder
}

TEST(silent_install_and_removal) {
    const Sandbox box;
    const fs::path elsewhere = box.root / L"My programs";
    CHECK_EQ(installSilently({.relaunch = true, .folder = elsewhere.wstring()}, samplePayload()), 0);
    CHECK(fs::exists(elsewhere / L"AtomPlayer.exe"));
    CHECK(waitFor([&] { return fs::exists(elsewhere / L"started.txt"); }));
    test::pump(200);
    fs::remove(elsewhere / L"started.txt");
    CHECK_EQ(installSilently({.update = true, .folder = L"C:\\ignored"}, samplePayload()), 0);
    CHECK_EQ(findExisting().folder, elsewhere.wstring());
    CHECK_EQ(removeSilently(elsewhere.wstring()), 0);
    CHECK(!fs::exists(elsewhere));
}

TEST(silent_update_waits_for_a_player_that_is_just_starting) {
    const Sandbox box;
    installFirst();
    box.pretendVersion(L"0.9.0");
    const std::wstring exe = (box.app() / L"AtomPlayer.exe").wstring();
    std::wstring command = L"\"" + exe + L"\" --film";
    STARTUPINFOW start{.cb = sizeof start};
    PROCESS_INFORMATION process{};
    REQUIRE(CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &process));
    CloseHandle(process.hThread);
    const Handle player(process.hProcess);
    CHECK_EQ(installSilently({.update = true}, samplePayload()), 0);
    CHECK_EQ(WaitForSingleObject(player.get(), 0), DWORD{WAIT_OBJECT_0});
    CHECK(fs::exists(box.app() / L"film ended.txt"));      // by itself: nobody closed the window
    CHECK(findExisting().version == appVersion());
}

// ---- pictures --------------------------------------------------------------------------------------------------

namespace {

class Album {
public:
    Album(fs::path folder, std::wstring suffix) : folder_(std::move(folder)), suffix_(std::move(suffix)) {}
    void add(const Visitor& v, const wchar_t* name) const {
        test::pump(60);
        addAtOnce(v, name);
    }
    void addAtOnce(const Visitor& v, const wchar_t* name) const {                  // before Windows notices where the pointer really is
        v.window.paintNow();
        const std::wstring file = (folder_ / (std::wstring(L"setup-") + name + suffix_ + L".png")).wstring();
        if (!test::savePicture(v.window.hwnd(), file)) std::printf("cannot write %ls\n", file.c_str());
    }
private:
    fs::path folder_;
    std::wstring suffix_;
};

std::wstring driveWithoutPermissions() {
    for (wchar_t letter = L'C'; letter <= L'Z'; ++letter) {
        const std::wstring drive{letter, L':', L'\\'};
        if (GetDriveTypeW(drive.c_str()) == DRIVE_FIXED && !driveHasPermissions(drive)) return drive;
    }
    return {};
}

void takePictures(const Album& album) {
    const std::span<const uint8_t> payload = samplePayload();
    {
        const Sandbox box;
        box.usePrograms(L"C:\\Users\\Sam\\AppData\\Local\\Programs");               // nothing is written there
        InstallWindow window({}, payload);
        const Visitor v(window);
        album.add(v, L"start");
        v.key(VK_TAB);
        v.key(VK_TAB);
        album.add(v, L"start-keyboard");
        v.point(16, 14);
        album.addAtOnce(v, L"start-pointer");
        SendMessageW(window.hwnd(), WM_NCACTIVATE, FALSE, 0);
        v.point(300, 100);
        album.add(v, L"start-inactive");
    }
    {
        const Sandbox box;
        InstallWindow window({.folder = L"C:\\Windows\\Atom Player"}, payload);
        album.add(Visitor(window), L"unsuitable");
    }
    {
        const Sandbox box;
        fs::remove(box.root / L"Desktop");
        std::ofstream(box.root / L"Desktop") << "a file where the folder should be";
        InstallWindow window({}, payload);
        const Visitor v(window);
        v.key(VK_RETURN);
        if (v.reaches(kReady)) album.add(v, L"done-remark");
    }
    if (const std::wstring drive = driveWithoutPermissions(); !drive.empty()) {
        const Sandbox box;
        box.usePrograms(drive + L"Programs");
        InstallWindow window({}, payload);
        album.add(Visitor(window), L"open-drive");
    }
    {
        const Sandbox box;
        fs::create_directories(box.programs.parent_path());
        std::ofstream(box.programs) << "a file where the folder should be";
        InstallWindow window({}, payload);
        const Visitor v(window);
        v.key(VK_RETURN);
        if (v.reaches(L"Atom Player could not be installed.")) album.add(v, L"failed");
    }
    const Sandbox box;
    {
        const Handle inUse(CreateMutexW(nullptr, TRUE, L"Local\\AtomPlayer.Setup"));
        InstallWindow window({}, payload);
        const Visitor v(window);
        v.key(VK_TAB);
        v.key(VK_RETURN);
        if (v.reaches(L"Atom Player could not be installed.")) album.add(v, L"failed-twice");
    }
    {
        InstallWindow window({}, payload);
        const Visitor v(window);
        v.key(VK_RETURN);
        test::pump(500);
        album.add(v, L"working");
        v.key(VK_ESCAPE);
        album.addAtOnce(v, L"cancelling");
        if (v.reaches(kAsk)) v.key(VK_RETURN);
        if (v.reaches(kReady)) album.add(v, L"done");
    }
    {
        InstallWindow window({}, payload);
        album.add(Visitor(window), L"reinstall");
    }
    box.pretendVersion(L"0.9.2");
    {
        InstallWindow window({}, payload);
        album.add(Visitor(window), L"update");
    }
    box.pretendVersion(L"9.1.0");
    {
        InstallWindow window({}, payload);
        album.add(Visitor(window), L"newer");
    }
    RemoveWindow window(box.app().wstring());
    const Visitor v(window);
    album.add(v, L"remove");
    v.key(VK_RETURN);
    if (v.reaches(L"Atom Player was removed.")) album.add(v, L"removed");
}

bool isPretendPlayer() { return lastName(ownPath()) == L"AtomPlayer.exe"; }

// The window comes a moment after the process, and stays open for longer than the installer waits.
int playFilm() {
    Sleep(300);
    WNDCLASSW type{};
    type.lpszClassName = L"AtomSetupPreviewPlayer";
    type.lpfnWndProc = [](HWND window, UINT message, WPARAM w, LPARAM l) -> LRESULT {
        if (message == WM_TIMER) std::ofstream(parentFolder(ownPath()) + L"\\film ended.txt").close();
        if (message == WM_TIMER || message == WM_CLOSE) PostQuitMessage(0);
        return DefWindowProcW(window, message, w, l);
    };
    RegisterClassW(&type);
    const HWND window = CreateWindowW(type.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
    SetPropW(window, L"AtomPlayer.Main", reinterpret_cast<HANDLE>(1));
    SetTimer(window, 1, 2500, nullptr);
    for (MSG message; GetMessageW(&message, nullptr, 0, 0) > 0;) DispatchMessageW(&message);
    return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    hardenProcess();
    if (isPretendPlayer() && argc > 1) return playFilm();
    if (isPretendPlayer()) {                               // started by launch() from the install folder
        std::ofstream(parentFolder(ownPath()) + L"\\started.txt").close();
        return 0;
    }
    std::map<std::wstring, std::wstring> options;
    for (int i = 1; i < argc; i += 2) options[argv[i]] = i + 1 < argc ? argv[i + 1] : L"";
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int code = 2;
    if (options.contains(L"--shot")) {
        const float scale = options.contains(L"--scale") ? std::stof(options[L"--scale"]) : 1.0f;
        ui::forceScale(scale);
        takePictures(Album(options[L"--shot"], L"-" + std::to_wstring(std::lround(scale * 100))));
        code = test::failures != 0;
    } else if (options.contains(L"--test")) {
        std::string filter = fs::path(options[L"--test"]).string(), program;
        char* arguments[] = {program.data(), filter.data()};
        fs::create_directories(tempFolder());
        SetEnvironmentVariableW(L"TMP", tempFolder().c_str());
        code = test::run(2, arguments);
    } else {
        std::puts("setup_preview --test [name] | --shot <folder> [--scale <1.5>]");
    }
    ui::shutdownGraphics();
    CoUninitialize();
    std::error_code ignored;
    fs::remove_all(scratchRoot(), ignored);
    return code;
}
