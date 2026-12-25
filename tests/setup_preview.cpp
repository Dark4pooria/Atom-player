// The real setup windows on a pretend user: private registry, scratch folders, small programs. Never takes the focus.
//   setup_preview --test [name]                       behaviour checks with synthetic input
//   setup_preview --shot <folder> [--scale <1.5>]     saves a picture of every page
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include "capture.h"
#include "check.h"
#include "core/format.h"
#include "core/hardening.h"
#include "core/settings.h"
#include "core/version.h"
#include "setup/command_line.h"
#include "setup/files.h"
#include "setup/install_window.h"
#include "setup/locations.h"
#include "setup/payload.h"
#include "setup/protection.h"
#include "setup/remove_window.h"
#include "setup/silent.h"
#include "ui/controls.h"
#include "ui/internal.h"
#include "ui/theme.h"
#include "window_shot.h"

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
    // The window says where its parts are; what is not on show has no place.
    std::map<std::string, ui::Rect> places() const {
        std::map<std::string, ui::Rect> all;
        window.places([&](std::string_view name, ui::Rect r) { all.emplace(name, r); });
        return all;
    }
    ui::Rect place(const std::string& name) const {
        const auto all = places();
        const auto found = all.find(name);
        if (found == all.end()) { test::fail(__FILE__, __LINE__, "not on show: " + name); return {}; }
        return found->second;
    }
    LPARAM middleOf(const std::string& name) const {
        const ui::Rect r = place(name);
        return MAKELPARAM(std::lround((r.x + r.w / 2) * window.scale()), std::lround((r.y + r.h / 2) * window.scale()));
    }
    void click(const std::string& name) const {
        const LPARAM at = middleOf(name);
        for (const UINT message : {WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP}) SendMessageW(window.hwnd(), message, 0, at);
    }
    void point(const std::string& name) const { SendMessageW(window.hwnd(), WM_MOUSEMOVE, 0, middleOf(name)); }
    LRESULT partAt(float x, float y) const {
        POINT at{std::lround(x * window.scale()), std::lround(y * window.scale())};
        ClientToScreen(window.hwnd(), &at);
        return SendMessageW(window.hwnd(), WM_NCHITTEST, 0, MAKELPARAM(at.x, at.y));
    }
    bool isClosed() const { return !window.hwnd(); }
    SetupWindow& window;
};

const std::wstring kAsk = L"Atom Player", kInstalling = L"Installing Atom Player", kReady = L"Atom Player is ready.";

void installFirst(const CommandLine& line = {}) {
    CHECK_EQ(installSilently(line, samplePayload()), 0);
}

std::wstring driveWithoutPermissions() {
    for (wchar_t letter = L'C'; letter <= L'Z'; ++letter) {
        const std::wstring drive{letter, L':', L'\\'};
        if (GetDriveTypeW(drive.c_str()) == DRIVE_FIXED && !driveHasPermissions(drive)) return drive;
    }
    return {};
}

// Pages that are hard to reach by themselves.
struct AnyInstall : InstallWindow {
    using InstallWindow::InstallWindow, InstallWindow::onFailed, InstallWindow::onSucceeded;
};
struct AnyRemoval : RemoveWindow {
    using RemoveWindow::RemoveWindow, RemoveWindow::onFailed, RemoveWindow::onSucceeded;
};

// The longest reason there is, and a folder whose names are long as well.
const std::wstring kLongFolder = L"C:\\Users\\Sam\\AppData\\Local\\A folder with a name as long as nobody would ever choose for his programs\\" + std::wstring(90, L'W');

std::wstring longestReason() {
    std::wstring reason;
    for (const DWORD code : {ERROR_ACCESS_DENIED, ERROR_SHARING_VIOLATION, ERROR_DISK_FULL, ERROR_NOT_SUPPORTED, ERROR_INVALID_OWNER, ERROR_WRITE_PROTECT})
        if (const std::wstring sentence = systemMessage(code); sentence.size() > reason.size()) reason = sentence;
    return L"Windows did not let Atom Player protect the folder " + kLongFolder + L". " + reason;
}

// The end of a reason comes from Windows, in the user's language: "Another process is using this file."
const std::pair<const char*, const wchar_t*> kSentences[] = {
    {"Russian", L"\u0411\u0430\u0437\u0430 \u0434\u0430\u043d\u043d\u044b\u0445 \u0437\u0430\u043d\u044f\u0442\u0430 \u0434\u0440\u0443\u0433\u0438\u043c \u043f\u0440\u043e\u0446\u0435\u0441\u0441\u043e\u043c."},
    {"Japanese", L"\u30d7\u30ed\u30bb\u30b9\u306f\u30d5\u30a1\u30a4\u30eb\u306b\u30a2\u30af\u30bb\u30b9\u3067\u304d\u307e\u305b\u3093\u3002\u5225\u306e\u30d7\u30ed\u30bb\u30b9\u304c\u4f7f\u7528\u4e2d\u3067\u3059\u3002"},
    {"Chinese", L"\u53e6\u4e00\u4e2a\u7a0b\u5e8f\u6b63\u5728\u4f7f\u7528\u6b64\u6587\u4ef6\uff0c\u8fdb\u7a0b\u65e0\u6cd5\u8bbf\u95ee\u3002"},
    {"Korean", L"\ub2e4\ub978 \ud504\ub85c\uc138\uc2a4\uac00 \ud30c\uc77c\uc744 \uc0ac\uc6a9 \uc911\uc774\uae30 \ub54c\ubb38\uc5d0 \uc561\uc138\uc2a4 \ud560 \uc218 \uc5c6\uc2b5\ub2c8\ub2e4."},
    {"Thai", L"\u0e01\u0e23\u0e30\u0e1a\u0e27\u0e19\u0e01\u0e32\u0e23\u0e44\u0e21\u0e48\u0e2a\u0e32\u0e21\u0e32\u0e23\u0e16\u0e40\u0e02\u0e49\u0e32\u0e16\u0e36\u0e07\u0e41\u0e1f\u0e49\u0e21\u0e44\u0e14\u0e49"},
    {"Arabic", L"\u0644\u0627 \u064a\u0645\u0643\u0646 \u0644\u0644\u0639\u0645\u0644\u064a\u0629 \u0627\u0644\u0648\u0635\u0648\u0644 \u0625\u0644\u0649 \u0627\u0644\u0645\u0644\u0641."},
    {"Hindi", L"\u092a\u094d\u0930\u0915\u094d\u0930\u093f\u092f\u093e \u0907\u0938 \u092b\u093c\u093e\u0907\u0932 \u0924\u0915 \u0928\u0939\u0940\u0902 \u092a\u0939\u0941\u0901\u091a \u0938\u0915\u0924\u0940."},
};

std::wstring reasonWith(const wchar_t* sentence) {
    return L"Windows did not let Atom Player protect the folder C:\\Users\\Sam\\AppData\\Local\\Programs\\Atom Player. " + std::wstring(sentence);
}

// Every text has the room it needs, lies in the card or in its button, and touches nothing.
void checkTexts(const Visitor& v) {
    const auto places = v.places();
    const ui::Rect card = places.at("card");
    const auto within = [](ui::Rect inner, ui::Rect outer) {
        return inner.x >= outer.x && inner.y >= outer.y && inner.right() <= outer.right() + 0.01f && inner.bottom() <= outer.bottom() + 0.01f;
    };
    for (const auto& [name, r] : places) {
        const bool inCard = name != "card" && name != "minimize" && name != "close" && name != "primary" && name != "secondary";
        if (inCard && !within(r, card.inset(8, 8))) test::fail(__FILE__, __LINE__, name + " leaves the card");
        if (!within(r, {0, 0, v.window.size().w, v.window.size().h})) test::fail(__FILE__, __LINE__, name + " leaves the window");
        for (const auto& [other, o] : places)
            if (name < other && name != "card" && other != "card" && r.w > 0 && r.h > 0 && o.w > 0 && o.h > 0 &&
                r.x < o.right() && o.x < r.right() && r.y < o.bottom() && o.y < r.bottom())
                test::fail(__FILE__, __LINE__, name + " lies on " + other);
    }
    for (const Words& words : v.window.texts()) {
        if (words.text.empty()) continue;
        const std::string text = toUtf8(words.text.substr(0, 60));
        if (std::none_of(places.begin(), places.end(), [&](const auto& place) { return place.first != "card" && within(words.box, place.second); }))
            test::fail(__FILE__, __LINE__, "outside its part of the window: " + text);
        if (words.wrap) {
            const auto layout = ui::textLayout(words.text, words.style, true, {words.box.w, 1000}, ui::Align::Center);
            DWRITE_TEXT_METRICS m{};
            REQUIRE(layout && SUCCEEDED(layout->GetMetrics(&m)));
            if (m.height > words.box.h + 0.5f || m.width > words.box.w) test::fail(__FILE__, __LINE__, "cut off: " + text);
        } else if (ui::measureText(words.text, words.style) > words.box.w) {
            test::fail(__FILE__, __LINE__, "cut off: " + text);
        }
    }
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
    const std::wstring shorter = shortPath(kLongFolder, 200);                        // a name that is too long by itself
    CHECK(shorter.starts_with(L"C:\\\u2026\\WWW") && shorter.ends_with(L"W\u2026"));
    CHECK(ui::measureText(shorter, ui::TextStyle::Body) > 150);
    std::wstring clapperboards = L"C:\\a";                                           // each takes two units, and the end never falls between them
    for (int i = 0; i < 40; ++i) clapperboards += L"\U0001F3AC";
    for (float width = 170; width < 190; ++width) CHECK(IS_LOW_SURROGATE(*(shortPath(clapperboards, width).end() - 2)));
    CHECK_EQ(shortPath(L"", 1), std::wstring());
}

TEST(the_card_holds_every_text) {
    const Sandbox box;
    const std::wstring open = driveWithoutPermissions();
    for (const float scale : {1.0f, 1.5f, 2.0f, 3.0f}) {
        ui::forceScale(scale);
        for (const std::wstring& folder : {box.app().wstring(), kLongFolder, L"C:\\Windows" + kLongFolder.substr(2), open.empty() ? open : open + kLongFolder.substr(3)}) {
            if (folder.empty()) continue;
            AnyInstall window({.folder = folder}, samplePayload());
            const Visitor v(window);
            CHECK_EQ(window.scale(), scale);
            checkTexts(v);
            window.onFailed(longestReason());
            checkTexts(v);
            window.onSucceeded(longestReason());
            checkTexts(v);
            window.onSucceeded({});
            checkTexts(v);
        }
        for (const std::wstring& folder : {box.app().wstring(), kLongFolder}) {
            AnyRemoval window(folder);
            const Visitor v(window);
            checkTexts(v);
            window.onFailed(longestReason());              // the first time with the whole path in it
            checkTexts(v);
            window.onSucceeded({});
            checkTexts(v);
        }
    }
    installFirst();
    box.pretendVersion(L"999.888.777");
    for (const float scale : {1.0f, 1.5f, 2.0f, 3.0f}) {
        ui::forceScale(scale);
        InstallWindow window({}, samplePayload());
        checkTexts(Visitor(window));
    }
    ui::forceScale(0);
}

TEST(messages_of_windows_in_other_languages_fit) {
    const Sandbox box;
    AnyInstall window({}, samplePayload());
    AnyRemoval removal(box.app().wstring());
    const Visitor v(window), r(removal);
    for (const auto& [language, sentence] : kSentences) {
        const int before = test::failures;
        for (const std::wstring& reason : {std::wstring(sentence), reasonWith(sentence), reasonWith(sentence) + L" " + sentence}) {
            window.onFailed(reason);
            checkTexts(v);
            removal.onFailed(reason);
            checkTexts(r);
        }
        if (test::failures != before) std::printf("  in %s\n", language);
    }
}

TEST(the_options_share_their_edges) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    const float left = v.place("folder").x, right = v.place("change").right(), square = 1;       // that much beside the square of a checkbox
    CHECK_NEAR(v.place("desktop").x + square, v.place("note").x, 0.5);
    CHECK_NEAR(v.place("desktop").x - left, right - v.place("openwith").right(), 1);
    CHECK_NEAR(v.place("startmenu").x - v.place("desktop").right(), v.place("openwith").x - v.place("startmenu").right(), 1);
}

TEST(the_card_holds_the_progress) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    v.key(VK_RETURN);
    test::pump(300);
    CHECK(v.shows(kInstalling));
    checkTexts(v);
    CHECK_EQ(v.place("progress").h, 6.0f);
    CHECK(!v.places().contains("folder") && !v.places().contains("primary"));
    CHECK(v.reaches(kReady));
    CHECK(!v.places().contains("progress") && !v.places().contains("status"));
}

TEST(setup_has_inter_and_glows) {
    ui::initGraphics();
    const float inter = ui::measureText(L"Atom Player", ui::TextStyle::Display);
    ui::useSystemFontOnly(true);
    const float other = ui::measureText(L"Atom Player", ui::TextStyle::Display);
    ui::useSystemFontOnly(false);
    CHECK(std::abs(inter - other) > 1);
    for (const wchar_t* name : {L"AtomPlayerSetup.exe", L"Uninstall.exe"}) {         // where they have been built as well
        const HMODULE program = LoadLibraryExW((parentFolder(ownPath()) + L"\\" + name).c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
        if (!program) continue;
        CHECK(SizeofResource(program, FindResourceW(program, L"INTER", RT_RCDATA)) > 100'000);
        FreeLibrary(program);
    }

    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    window.paintNow();
    const test::Shot shot = test::shoot(window.hwnd());
    const auto at = [&](float x, float y) {
        const uint32_t p = shot.pixels[static_cast<size_t>(std::lround(y * window.scale())) * shot.width() + std::lround(x * window.scale())];
        return ui::Color{(p >> 16 & 255) / 255.0f, (p >> 8 & 255) / 255.0f, (p & 255) / 255.0f, 1};
    };
    const ui::Size size = window.size();
    const ui::Rect card = v.place("card"), primary = v.place("primary");
    const ui::Color red = at(8, 8), blue = at(8, size.h * 0.65f), plain = at(size.w - 8, size.h / 2), glass = at(card.right() - 12, size.h / 2);
    CHECK(red.r > red.b + 0.1f);
    CHECK(blue.b > blue.r + 0.1f);
    CHECK_NEAR(plain.r, ui::theme::window.r, 0.01);
    CHECK_NEAR(plain.b, ui::theme::window.b, 0.01);
    CHECK(glass.r > plain.r + 0.02f);
    const ui::Color button = at(primary.x + 6, primary.y + primary.h / 2);
    CHECK_NEAR(button.r, ui::theme::accent.r, 0.02);
    CHECK_NEAR(button.b, ui::theme::accent.b, 0.02);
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

TEST(buttons_at_the_right_minimise_and_close) {
    const Sandbox box;
    InstallWindow window({}, samplePayload());
    const Visitor v(window);
    const ui::Rect minimize = v.place("minimize"), close = v.place("close"), card = v.place("card");
    CHECK(close.right() <= window.size().w && close.x > window.size().w - 60 && minimize.right() <= close.x);
    CHECK(!(GetWindowLongW(window.hwnd(), GWL_STYLE) & WS_MAXIMIZEBOX));
    CHECK_EQ(v.partAt(30, 20), LRESULT{HTCAPTION});        // the strip moves the window
    CHECK_EQ(v.partAt(minimize.x - 20, 36), LRESULT{HTCAPTION});
    for (const ui::Rect r : {minimize, close, card}) CHECK_EQ(v.partAt(r.x + r.w / 2, r.y + r.h / 2), LRESULT{HTCLIENT});
    v.click("minimize");
    CHECK(IsIconic(window.hwnd()) && !v.isClosed());
    ShowWindow(window.hwnd(), SW_SHOWNOACTIVATE);
    CHECK(!IsZoomed(window.hwnd()));
    v.click("close");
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
    v.click("primary");                                    // Install, at its new place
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
    const Version own = appVersion();
    for (const Version newer : {Version(own.major, own.minor, own.patch + 1), Version(own.major, own.minor + 1, 0), Version(own.major + 1, 0, 0), Version(999, 0, 0)}) {
        box.pretendVersion(fromUtf8(toString(newer)).c_str());
        InstallWindow window({}, samplePayload());
        const Visitor v(window);
        CHECK(v.shows(L"A newer version is installed."));
        v.key(VK_RETURN);
        CHECK(v.isClosed());
        CHECK_EQ(installSilently({}, samplePayload()), 1);
        CHECK_EQ(installSilently({.update = true}, samplePayload()), 1);
        CHECK(findExisting().version == newer);
    }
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
        v.key(VK_TAB);
        album.add(v, L"start-choice");
        v.point("close");
        album.addAtOnce(v, L"start-pointer");
        SendMessageW(window.hwnd(), WM_NCACTIVATE, FALSE, 0);
        v.point("icon");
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
    {
        const Sandbox box;
        AnyInstall window({.folder = kLongFolder}, payload);
        const Visitor v(window);
        window.onFailed(longestReason());
        album.add(v, L"failed-longest");
        window.onFailed(reasonWith(kSentences[1].second));
        album.add(v, L"failed-japanese");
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
    {
        AnyRemoval window(kLongFolder);
        const Visitor v(window);
        window.onFailed(longestReason());
        album.add(v, L"remove-failed");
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
