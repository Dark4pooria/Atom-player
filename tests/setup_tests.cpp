// Installer logic. Everything goes to a scratch folder, and the registry is a private hive file in there.
#include <windows.h>
#include <aclapi.h>
#include <bcrypt.h>
#include <dwmapi.h>
#include <sddl.h>
#include <winioctl.h>
#include <shlobj.h>
#include <propkey.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <thread>
#include "check.h"
#include "core/format.h"
#include "core/hardening.h"
#include "core/media_types.h"
#include "core/settings.h"
#include "core/version.h"
#include "setup/files.h"
#include "setup/install_steps.h"
#include "setup/locations.h"
#include "setup/payload.h"
#include "setup/private_copy.h"
#include "setup/protection.h"

namespace fs = std::filesystem;
using namespace atom;
using namespace atom::setup;

namespace {

using Bytes = std::vector<uint8_t>;
using Snapshot = std::map<std::wstring, std::string>;

Bytes bytesOf(std::string_view text) { return Bytes(text.begin(), text.end()); }

Bytes noise(size_t size, uint32_t seed) {
    std::mt19937 random(seed);
    Bytes bytes(size);
    for (uint8_t& b : bytes) b = static_cast<uint8_t>(random());
    return bytes;
}

void put(const fs::path& file, const Bytes& content) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(content.data()), static_cast<std::streamsize>(content.size()));
}
void put(const fs::path& file, std::string_view text) { put(file, bytesOf(text)); }

Bytes get(const fs::path& file) { return readFile(file.wstring()).value_or(bytesOf("(missing)")); }

Snapshot filesIn(const fs::path& folder) {
    Snapshot all;
    if (!fs::exists(folder)) return all;
    for (const auto& entry : fs::recursive_directory_iterator(folder)) {
        const Bytes content = entry.is_directory() ? Bytes{'/'} : get(entry.path());
        all[fs::relative(entry.path(), folder).wstring()] = std::string(content.begin(), content.end());
    }
    return all;
}

void addRegistry(HKEY parent, const std::wstring& path, Snapshot& all) {
    HKEY key;
    if (RegOpenKeyExW(parent, path.c_str(), 0, KEY_READ, &key)) return;
    all[path] = "key";
    wchar_t name[512];
    BYTE data[4096];
    for (DWORD i = 0, length, type, size; length = 512, size = sizeof data, RegEnumValueW(key, i, name, &length, nullptr, &type, data, &size) == 0; ++i)
        all[path + L"|" + name] = std::to_string(type) + ":" + std::string(reinterpret_cast<char*>(data), size);
    std::vector<std::wstring> children;
    for (DWORD i = 0, length; length = 512, RegEnumKeyExW(key, i, name, &length, nullptr, nullptr, nullptr, nullptr) == 0; ++i) children.push_back(name);
    RegCloseKey(key);
    for (const auto& child : children) addRegistry(parent, path + L"\\" + child, all);
}

fs::path scratchRoot() {
    static const fs::path root = fs::temp_directory_path() / ("atom-setup-tests-" + std::to_string(GetCurrentProcessId()));
    return root;
}

// A fresh fake user for each test.
class Sandbox {
public:
    Sandbox() : root(scratchRoot() / std::to_string(++count)) {
        fs::create_directories(root / L"desktop");
        if (RegLoadAppKeyW((root / L"registry.dat").c_str(), &registry, KEY_ALL_ACCESS, REG_PROCESS_APPKEY, 0)) test::fail(__FILE__, __LINE__, "no private registry");
        Locations places;
        places.registry = registry;
        places.programs = (root / L"programs").wstring();
        places.startMenu = (root / L"start").wstring();
        places.desktop = (root / L"desktop").wstring();
        places.profile = root.wstring();
        places.user = currentUser();
        places.tellExplorer = false;
        places.closeTimeoutMs = 1500;
        replaceLocations(places);
        setDataRoot((root / L"data").wstring());
    }
    ~Sandbox() { RegCloseKey(registry); }
    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;

    Snapshot registryEntries() const { Snapshot all; addRegistry(registry, L"Software", all); return all; }
    std::wstring text(const std::wstring& key, const std::wstring& name) const {
        wchar_t value[1024];
        DWORD size = sizeof value;
        return RegGetValueW(registry, key.c_str(), name.c_str(), RRF_RT_REG_SZ, nullptr, value, &size) ? L"(missing)" : value;
    }
    void setText(const std::wstring& key, const std::wstring& name, const std::wstring& value) const {
        RegSetKeyValueW(registry, key.c_str(), name.c_str(), REG_SZ, value.c_str(), static_cast<DWORD>((value.size() + 1) * 2));
    }
    DWORD number(const std::wstring& key, const std::wstring& name) const {
        DWORD value = 0, size = sizeof value;
        return RegGetValueW(registry, key.c_str(), name.c_str(), RRF_RT_REG_DWORD, nullptr, &value, &size) ? 12345 : value;
    }
    fs::path app() const { return root / L"programs" / L"Atom Player"; }
    fs::path desktopLink() const { return root / L"desktop" / L"Atom Player.lnk"; }
    fs::path startLink() const { return root / L"start" / L"Atom Player.lnk"; }

    const fs::path root;
    HKEY registry = nullptr;
private:
    static inline int count = 0;
};

Bytes pack(const Sandbox& box, const std::map<std::wstring, Bytes>& files) {
    const fs::path work = box.root / L"work";
    fs::remove_all(work);
    for (const auto& [name, content] : files) put(work / L"in" / name, content);
    std::string error;
    if (!writePayload((work / L"in").wstring(), (work / L"payload.bin").wstring(), error)) test::fail(__FILE__, __LINE__, "pack: " + error);
    return get(work / L"payload.bin");
}

std::map<std::wstring, Bytes> programFiles(const std::string& version) {
    return {{L"AtomPlayer.exe", bytesOf("player " + version)}, {L"Uninstall.exe", bytesOf("uninstaller " + version)},
            {L"engine\\libmpv-2.dll", noise(100'000, 7)}, {L"engine\\version.txt", bytesOf("engine " + version)}};
}

const Progress kNoProgress;

bool installDefault(const Bytes& payload) {
    std::wstring error;
    const bool done = install(defaultOptions(), payload, kNoProgress, error);
    if (!error.empty()) std::printf("  install: %s\n", toUtf8(error).c_str());
    return done && error.empty();
}

bool isCleanOfLeftovers(const fs::path& folder) {
    const Snapshot files = filesIn(folder);
    return std::none_of(files.begin(), files.end(), [](auto& f) { return f.first.ends_with(L".new") || f.first.ends_with(L".atom-old"); });
}

// The index of a payload starts at 44 (magic 8, size 4, hash 32). Makes an edited index look genuine again.
void rehash(Bytes& payload) {
    uint32_t size;
    std::memcpy(&size, payload.data() + 8, 4);
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, payload.data() + 44, size, payload.data() + 12, 32);
}

Bytes withName(Bytes payload, std::wstring_view from, std::wstring_view to) {
    const auto* f = reinterpret_cast<const uint8_t*>(from.data());
    const auto at = std::search(payload.begin(), payload.end(), f, f + from.size() * 2);
    if (from.size() != to.size() || at == payload.end()) { test::fail(__FILE__, __LINE__, "bad test name"); return payload; }
    std::memcpy(&*at, to.data(), to.size() * 2);
    rehash(payload);
    return payload;
}

HANDLE startCopy(const fs::path& exe, const std::wstring& arguments) {         // this test program under another name
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    fs::create_directories(exe.parent_path());
    fs::copy_file(self, exe, fs::copy_options::overwrite_existing);
    std::wstring command = L"\"" + exe.wstring() + L"\" " + arguments;
    STARTUPINFOW start{.cb = sizeof start};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, exe.parent_path().c_str(), &start, &process)) return nullptr;
    CloseHandle(process.hThread);
    return process.hProcess;
}

HANDLE startPlayer(const fs::path& exe, const std::wstring& behaviour) {       // returns when its window is there
    const std::wstring ready = L"Local\\atom-setup-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const Handle event(CreateEventW(nullptr, TRUE, FALSE, ready.c_str()));
    const HANDLE process = startCopy(exe, L"--player " + behaviour + L" " + ready);
    CHECK(process && WaitForSingleObject(event.get(), 5000) == WAIT_OBJECT_0);
    return process;
}

void stop(const Handle& process) {
    TerminateProcess(process.get(), 0);
    WaitForSingleObject(process.get(), 2000);
}

bool isRunning(const Handle& process) { return WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT; }

// --player: an invisible window that looks like the player's main window to the installer.
int actAsPlayer(const std::string& behaviour, const std::string& readyEvent) {
    static const bool stubborn = behaviour == "stubborn" || behaviour == "leaving";         // the second one ends by itself
    WNDCLASSW type{};
    type.lpszClassName = L"AtomSetupTestPlayer";
    type.lpfnWndProc = [](HWND window, UINT message, WPARAM w, LPARAM l) -> LRESULT {
        if (message == WM_CLOSE && stubborn) return 0;
        if (message == WM_DESTROY || message == WM_TIMER) PostQuitMessage(0);
        return DefWindowProcW(window, message, w, l);
    };
    RegisterClassW(&type);
    const HWND window = CreateWindowW(type.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
    if (behaviour != "helper") SetPropW(window, L"AtomPlayer.Main", reinterpret_cast<HANDLE>(1));
    SetTimer(window, 1, behaviour == "leaving" ? 400 : 15'000, nullptr);             // never outlive a broken test
    const Handle event(OpenEventA(EVENT_MODIFY_STATE, FALSE, readyEvent.c_str()));
    SetEvent(event.get());
    for (MSG message; GetMessageW(&message, nullptr, 0, 0) > 0;) DispatchMessageW(&message);
    return 0;
}

// --uninstall-self: what Uninstall.exe does when it runs from the folder it removes.
int uninstallSelf() {
    const std::wstring folder = fs::current_path().wstring();
    Sandbox box;
    std::wstring error;
    const bool done = uninstall(folder, false, kNoProgress, error);
    if (!done) std::printf("  %s\n", toUtf8(error).c_str());
    return done ? 0 : 1;
}

}  // namespace

// --- Payload ---

TEST(safe_relative_paths) {
    for (const wchar_t* good : {L"a", L"AtomPlayer.exe", L"engine\\libmpv-2.dll", L"a b\\\x65E5\x672C\x8A9E.txt", L".hidden", L"com10.txt", L"a..b"})
        CHECK(isSafeRelativePath(good));
    for (const wchar_t* bad : {L"", L"..", L"..\\a", L"a\\..\\b", L".", L"\\a", L"a\\", L"a\\\\b", L"C:\\a", L"C:a", L"a:stream", L"a/b", L"a*", L"a?", L"a\nb",
                               L"CON", L"nul.txt", L"nul .txt", L"x\\Com1.log", L"a.", L"a ", L"dir.\\a"})
        CHECK(!isSafeRelativePath(bad));
    CHECK(!isSafeRelativePath(std::wstring(200, L'a')));
}

TEST(payload_round_trip_with_odd_files) {
    Sandbox box;
    constexpr size_t chunk = 8u << 20;
    const std::map<std::wstring, Bytes> files{
        {L"empty.txt", {}}, {L"z-empty", {}}, {L"one byte", {42}}, {L"no extension", bytesOf("text")}, {L".dot", bytesOf("dot")},
        {L"deep\\er\\and deeper\\file.bin", noise(70'000, 1)}, {L"\x65E5\x672C\x8A9E \x00E9\x00E8 \xD83C\xDFAC.txt", bytesOf("unicode")},
        {L"percent %20 #1 & 'q'.txt", bytesOf("signs")}, {L"exact chunk.bin", Bytes(chunk, 0x5A)}, {L"noise.bin", noise(chunk + 1, 2)}};
    const Bytes payload = pack(box, files);
    const auto listed = listPayload(payload);
    CHECK_EQ(listed.size(), files.size());
    for (const auto& file : listed) CHECK(files.contains(file.relativePath) && files.at(file.relativePath).size() == file.size);

    const fs::path out = box.root / L"out", in = box.root / L"work" / L"in";
    double last = 0;
    bool rising = true;
    std::wstring error;
    CHECK(extractPayload(payload, out.wstring(), [&](double f, const std::wstring&) { rising = rising && f >= last && f <= 1; last = f; return true; }, error));
    CHECK(rising);
    CHECK_EQ(last, 1.0);
    CHECK(filesIn(out) == filesIn(in));
    put(out / L"one byte", "changed");                     // and again over existing files
    SetFileAttributesW((out / L"one byte").c_str(), FILE_ATTRIBUTE_READONLY);
    CHECK(extractPayload(payload, out.wstring(), {}, error));
    CHECK(filesIn(out) == filesIn(in));
}

TEST(payload_is_repeatable_and_refuses_an_empty_folder) {
    Sandbox box;
    CHECK(pack(box, programFiles("1")) == pack(box, programFiles("1")));
    std::string error;
    fs::create_directories(box.root / L"nothing");
    CHECK(!writePayload((box.root / L"nothing").wstring(), (box.root / L"x").wstring(), error));
    CHECK(!writePayload((box.root / L"not there").wstring(), (box.root / L"x").wstring(), error));
    CHECK(!error.empty());
}

TEST(payload_of_empty_files_only) {
    Sandbox box;
    const Bytes payload = pack(box, {{L"a", {}}, {L"b\\c", {}}});
    std::wstring error;
    CHECK(extractPayload(payload, (box.root / L"out").wstring(), [](double f, const std::wstring&) { return f == 1; }, error));
    CHECK_EQ(filesIn(box.root / L"out").size(), size_t{3});
}

TEST(payload_detects_damage_anywhere) {
    Sandbox box;
    const Bytes good = pack(box, programFiles("1"));
    const fs::path out = box.root / L"out";
    const auto refused = [&](const Bytes& payload) {
        std::wstring error;
        return !extractPayload(payload, out.wstring(), {}, error) && !error.empty() && !fs::exists(out);
    };
    std::vector<size_t> places{0, 7, 8, 11, 12, 43, 44, 48, 52, 70};
    for (size_t at = 0; at < good.size(); at += 997) places.push_back(at);
    for (size_t at : places) {
        Bytes bad = good;
        bad[at] ^= 0x10;
        if (!refused(bad)) test::fail(__FILE__, __LINE__, "damage not noticed at byte " + std::to_string(at) + " of " + std::to_string(good.size()));
    }
    for (size_t size : {size_t{0}, size_t{8}, size_t{43}, size_t{44}, size_t{100}, good.size() - 1})
        CHECK(refused(Bytes(good.begin(), good.begin() + static_cast<ptrdiff_t>(size))));
    Bytes longer = good;
    longer.push_back(0);
    CHECK(refused(longer));
    CHECK(listPayload(longer).empty());
    CHECK(listPayload(bytesOf("MZ this is no payload at all, just some other resource of a program")).empty());
}

TEST(payload_refuses_hostile_index) {
    Sandbox box;
    const Bytes good = pack(box, {{L"aaaaaaaa", bytesOf("one")}, {L"bbbbbbbb", bytesOf("two")}});
    CHECK_EQ(listPayload(good).size(), size_t{2});
    CHECK_EQ(listPayload(withName(good, L"aaaaaaaa", L"sub\\file")).size(), size_t{2});       // the test's own edit is fine
    for (const wchar_t* name : {L"..\\a.txt", L"a\\..\\..\\", L"C:\\a.txt", L"\\\\srv\\sh", L"../a.txt", L"a.txt:st", L"nul.text", L"BBBBBBBB", L"aaaaaaa.", L"aaaa\0aaa"}) {
        const Bytes bad = withName(good, L"aaaaaaaa", std::wstring_view(name, 8));
        std::wstring error;
        CHECK(listPayload(bad).empty());
        CHECK(!extractPayload(bad, (box.root / L"out" / L"deep" / L"er").wstring(), {}, error));
    }
    const Bytes clash = pack(box, {{L"aaaaaaaa", bytesOf("one")}, {L"bbbbbbbb\\c", bytesOf("two")}});
    CHECK(listPayload(withName(clash, L"aaaaaaaa", L"BBBBBBBB")).empty());                    // a file and a folder of one name
    const Bytes shortClash = pack(box, {{L"aa", bytesOf("one")}, {L"bb\\c", bytesOf("two")}});
    CHECK(listPayload(withName(shortClash, L"aa", L"BB")).empty());
    CHECK(!fs::exists(box.root / L"out"));
    const auto withNumber = [&](size_t at, uint64_t value, size_t size) { Bytes b = good; std::memcpy(b.data() + at, &value, size); rehash(b); return b; };
    for (uint32_t value : {0u, 1u, 0x7FFFFFFFu, 0xFFFFFFFFu}) {
        CHECK(listPayload(withNumber(44, value, 4)).empty());      // chunk size
        CHECK(listPayload(withNumber(48, value, 4)).empty());      // file count
    }
    for (uint64_t value : {0xFFFFFFFFull, 0xFFFFFFFFFFFFFFFFull}) CHECK(listPayload(withNumber(52, value, 8)).empty());   // size of the first file
    for (uint64_t value : {0ull, 2ull, 4ull}) {                    // plausible, but wrong
        std::wstring error;
        CHECK(!extractPayload(withNumber(52, value, 8), (box.root / L"out").wstring(), {}, error));
    }
    CHECK(!fs::exists(box.root / L"out"));
}

TEST(payload_cancel_and_failure_leave_the_old_files) {
    Sandbox box;
    const fs::path out = box.root / L"out";
    auto files = programFiles("2");
    files[L"new folder\\big.bin"] = noise(9u << 20, 3);
    const Bytes payload = pack(box, files);
    put(out / L"AtomPlayer.exe", "old player");
    put(out / L"mine.txt", "mine");
    const Snapshot before = filesIn(out);
    std::wstring error;
    for (int stopAt = 1; stopAt <= 5; ++stopAt) {
        int calls = 0;
        CHECK(!extractPayload(payload, out.wstring(), [&](double, const std::wstring&) { return ++calls < stopAt; }, error));
        CHECK(filesIn(out) == before);
    }
    put(out / L"engine", "a file where a folder must go");
    CHECK(!extractPayload(payload, out.wstring(), {}, error));
    CHECK(error.find(L"engine") != error.npos);
    CHECK(get(out / L"AtomPlayer.exe") == bytesOf("old player"));
    CHECK(isCleanOfLeftovers(out));
}

TEST(payload_locked_file_rolls_back) {
    Sandbox box;
    const fs::path out = box.root / L"out";
    const Bytes payload = pack(box, programFiles("2"));
    for (const auto& [name, content] : programFiles("1")) put(out / name, content);
    const Snapshot before = filesIn(out);
    std::wstring error;
    {                                                      // the last file to be replaced
        const Handle lock(CreateFileW((out / L"engine" / L"version.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        CHECK(!extractPayload(payload, out.wstring(), {}, error));
    }
    CHECK(error.find(L"in use") != error.npos);
    CHECK(filesIn(out) == before);
}

TEST(the_real_engine_packs_small_and_unpacks_fast) {
    const fs::path engine = fs::path(ATOM_ROOT) / "third_party" / "mpv" / "libmpv-2.dll";
    if (!fs::exists(engine)) { std::puts("  no engine in third_party/mpv"); throw test::Skip{}; }
    Sandbox box;
    const Bytes original = get(engine), payload = pack(box, {{L"engine\\libmpv-2.dll", original}});
    CHECK(payload.size() < 36u << 20);                     // leaves room for the programs in a 45 MB setup
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto last = start;
    double longest = 0;
    const auto seconds = [](Clock::duration d) { return std::chrono::duration<double>(d).count(); };
    std::wstring error;
    CHECK(extractPayload(payload, (box.root / L"out").wstring(), [&](double, const std::wstring&) {
        longest = std::max(longest, seconds(Clock::now() - last));
        last = Clock::now();
        return true;
    }, error));
    std::printf("  %zu -> %zu bytes, unpacked in %.2f s, longest wait between progress calls %.0f ms\n", original.size(), payload.size(),
                seconds(Clock::now() - start), longest * 1000);
    CHECK(get(box.root / L"out" / L"engine" / L"libmpv-2.dll") == original);
}

// --- Install, update, uninstall ---

TEST(fresh_install_writes_everything) {
    Sandbox box;
    const Bytes payload = pack(box, programFiles("1"));
    CHECK(!findExisting().found);
    CHECK_EQ(defaultOptions().folder, box.app().wstring());
    CHECK(requiredBytes(payload) >= 100'000);
    CHECK(installDefault(payload));
    for (const auto& [name, content] : programFiles("1")) CHECK(get(box.app() / name) == content);
    CHECK(isCleanOfLeftovers(box.app()));

    const std::wstring exe = (box.app() / L"AtomPlayer.exe").wstring(), uninstaller = L"\"" + (box.app() / L"Uninstall.exe").wstring() + L"\"";
    const std::wstring entry = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\AtomPlayer", version = fromUtf8(toString(appVersion()));
    CHECK_EQ(box.text(entry, L"DisplayName"), L"Atom Player");
    CHECK_EQ(box.text(entry, L"DisplayVersion"), version);
    CHECK_EQ(box.text(entry, L"Publisher"), L"Dark4pooria");
    CHECK_EQ(box.text(entry, L"InstallLocation"), box.app().wstring());
    CHECK_EQ(box.text(entry, L"DisplayIcon"), exe + L",0");
    CHECK_EQ(box.text(entry, L"UninstallString"), uninstaller);
    CHECK_EQ(box.text(entry, L"QuietUninstallString"), uninstaller + L" /S");
    CHECK_EQ(box.number(entry, L"EstimatedSize"), DWORD{97});
    CHECK_EQ(box.number(entry, L"NoModify"), DWORD{1});
    CHECK_EQ(box.number(entry, L"NoRepair"), DWORD{1});

    const std::wstring open = L"\"" + exe + L"\" \"%1\"", classes = L"Software\\Classes\\";
    CHECK_EQ(box.text(classes + L"AtomPlayer.Media\\shell\\open\\command", L""), open);
    CHECK_EQ(box.text(classes + L"AtomPlayer.Media\\DefaultIcon", L""), L"\"" + exe + L"\",-2");
    CHECK_EQ(box.text(classes + L"Applications\\AtomPlayer.exe\\shell\\open\\command", L""), open);
    CHECK_EQ(box.text(L"Software\\RegisteredApplications", L"Atom Player"), L"Software\\AtomPlayer\\Capabilities");
    CHECK_EQ(box.text(L"Software\\AtomPlayer\\Capabilities", L"ApplicationName"), L"Atom Player");
    for (const wchar_t* extension : mediaExtensions()) {
        CHECK_EQ(box.text(classes + extension + L"\\OpenWithProgids", L"AtomPlayer.Media"), L"");
        CHECK_EQ(box.text(classes + L"Applications\\AtomPlayer.exe\\SupportedTypes", extension), L"");
        CHECK_EQ(box.text(L"Software\\AtomPlayer\\Capabilities\\FileAssociations", extension), L"AtomPlayer.Media");
        CHECK_EQ(box.text(classes + extension, L""), L"(missing)");                // never the default by itself
    }

    for (const fs::path& link : {box.desktopLink(), box.startLink()}) {
        Microsoft::WRL::ComPtr<IShellLinkW> shell;
        Microsoft::WRL::ComPtr<IPersistFile> file;
        Microsoft::WRL::ComPtr<IPropertyStore> properties;
        REQUIRE(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell))));
        REQUIRE(SUCCEEDED(shell.As(&file)) && SUCCEEDED(file->Load(link.c_str(), STGM_READ)) && SUCCEEDED(shell.As(&properties)));
        wchar_t target[MAX_PATH] = L"", folder[MAX_PATH] = L"";
        shell->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH);
        shell->GetWorkingDirectory(folder, MAX_PATH);
        PROPVARIANT id{};
        properties->GetValue(PKEY_AppUserModel_ID, &id);
        CHECK_EQ(std::wstring(target), exe);
        CHECK_EQ(std::wstring(folder), box.app().wstring());
        CHECK(id.vt == VT_LPWSTR && std::wstring_view(id.pwszVal) == L"AtomPlayer.AtomPlayer");
        PropVariantClear(&id);
    }
    const ExistingInstall existing = findExisting();
    CHECK(existing.found && existing.version == appVersion() && existing.folder == box.app().wstring());
    CHECK(existing.options.desktopShortcut && existing.options.startMenuShortcut && existing.options.openWith);
}

TEST(uninstall_leaves_no_trace_but_foreign_files) {
    Sandbox box;
    const Bytes payload = pack(box, programFiles("1"));
    box.setText(L"Software\\Classes\\.mp4", L"", L"Other.Player");                  // the user's default
    box.setText(L"Software\\Classes\\.mkv\\OpenWithProgids", L"Other.Player", L"");
    box.setText(L"Software\\RegisteredApplications", L"Other", L"x");
    const Snapshot registry = box.registryEntries();
    CHECK(installDefault(payload));
    CHECK_EQ(box.text(L"Software\\Classes\\.mp4", L""), L"Other.Player");
    put(box.app() / L"my notes.txt", "mine");
    put(box.app() / L"engine" / L"mine.conf", "mine");
    const fs::path data = localDataFolder();
    put(data / L"updates" / L"setup.exe", "update");
    put(data / L"cache" / L"shader", "cache");
    put(settingsFile(), "[audio]");
    std::wstring error;
    double last = 0;
    CHECK(uninstall(box.app().wstring(), false, [&](double f, const std::wstring&) { CHECK(f >= last); last = f; return true; }, error));
    CHECK(error.empty());
    CHECK_EQ(last, 1.0);
    CHECK(box.registryEntries() == registry);
    CHECK(filesIn(box.app()) == Snapshot({{L"engine", "/"}, {L"engine\\mine.conf", "mine"}, {L"my notes.txt", "mine"}}));
    CHECK(!fs::exists(box.desktopLink()) && !fs::exists(box.startLink()));
    for (const wchar_t* sub : {L"updates", L"cache"}) CHECK(!fs::exists(data / sub));
    CHECK(fs::exists(settingsFile()));
    CHECK(!uninstall(box.app().wstring(), false, kNoProgress, error));              // nothing of ours is there any more
    CHECK(get(box.app() / L"my notes.txt") == bytesOf("mine"));
}

TEST(uninstall_removes_the_folder_and_settings_when_asked) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    const std::wstring settings = settingsFile();
    put(settings, "[audio]");
    std::wstring error;
    CHECK(uninstall(box.app().wstring() + L"\\", true, kNoProgress, error));
    CHECK(!fs::exists(box.app()));
    CHECK(!fs::exists(settings));
    CHECK(box.registryEntries() == Snapshot({{L"Software", "key"}}));
}

TEST(uninstall_keeps_shortcuts_that_point_elsewhere) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    put(box.desktopLink(), "not even a shortcut");
    std::wstring error;
    CHECK(uninstall(box.app().wstring(), false, kNoProgress, error));
    CHECK(get(box.desktopLink()) == bytesOf("not even a shortcut"));
    CHECK(!fs::exists(box.startLink()));
}

TEST(update_keeps_choices_and_replaces_files) {
    Sandbox box;
    auto first = programFiles("1");
    first[L"old\\gone.txt"] = bytesOf("only in version 1");
    InstallOptions options = defaultOptions();
    options.folder = (box.root / L"my place").wstring();
    options.openWith = false;
    std::wstring error;
    CHECK(install(options, pack(box, first), kNoProgress, error));
    CHECK_EQ(box.text(L"Software\\RegisteredApplications", L"Atom Player"), L"(missing)");
    fs::remove(box.desktopLink());                         // the user did not want it after all
    const fs::path folder = options.folder;
    put(folder / L"mine.txt", "mine");

    InstallOptions update = defaultOptions();
    update.update = true;
    update.desktopShortcut = update.openWith = true;       // ignored: the earlier choices count
    update.folder = box.app().wstring();
    CHECK(install(update, pack(box, programFiles("2")), kNoProgress, error));
    CHECK(get(folder / L"AtomPlayer.exe") == bytesOf("player 2"));
    CHECK(get(folder / L"engine" / L"version.txt") == bytesOf("engine 2"));
    CHECK(get(folder / L"mine.txt") == bytesOf("mine"));
    CHECK(!fs::exists(folder / L"old"));
    CHECK(!fs::exists(box.app()));
    CHECK(isCleanOfLeftovers(folder));
    CHECK(!fs::exists(box.desktopLink()) && fs::exists(box.startLink()));
    CHECK_EQ(box.text(L"Software\\RegisteredApplications", L"Atom Player"), L"(missing)");
    const InstallOptions kept = findExisting().options;
    CHECK(!kept.desktopShortcut && kept.startMenuShortcut && !kept.openWith);
}

TEST(reinstall_with_fewer_options_removes_them) {
    Sandbox box;
    const Bytes payload = pack(box, programFiles("1"));
    CHECK(installDefault(payload));
    InstallOptions options = defaultOptions();
    options.desktopShortcut = options.openWith = false;
    std::wstring error;
    CHECK(install(options, payload, kNoProgress, error));
    CHECK(!fs::exists(box.desktopLink()) && fs::exists(box.startLink()));
    CHECK_EQ(box.text(L"Software\\Classes\\.mp4\\OpenWithProgids", L"AtomPlayer.Media"), L"(missing)");
    CHECK_EQ(box.text(L"Software\\Classes\\AtomPlayer.Media", L""), L"(missing)");
    CHECK_EQ(box.text(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\AtomPlayer", L"DisplayName"), L"Atom Player");
}

TEST(a_file_type_dropped_by_a_new_version_is_forgotten) {
    Sandbox box;
    const Bytes payload = pack(box, programFiles("1"));
    CHECK(installDefault(payload));
    box.setText(L"Software\\AtomPlayer\\Capabilities\\FileAssociations", L".oldtype", L"AtomPlayer.Media");
    box.setText(L"Software\\Classes\\.oldtype\\OpenWithProgids", L"AtomPlayer.Media", L"");
    CHECK(installDefault(payload));
    CHECK_EQ(box.text(L"Software\\AtomPlayer\\Capabilities\\FileAssociations", L".oldtype"), L"(missing)");
    CHECK(!box.registryEntries().contains(L"Software\\Classes\\.oldtype"));
}

TEST(install_into_another_folder_moves_the_program) {
    Sandbox box;
    const Bytes payload = pack(box, programFiles("1"));
    CHECK(installDefault(payload));
    put(box.app() / L"mine.txt", "mine");
    InstallOptions options = defaultOptions();
    options.folder = (box.root / L"elsewhere").wstring();
    std::wstring error;
    CHECK(install(options, payload, kNoProgress, error));
    CHECK(filesIn(box.app()) == Snapshot({{L"mine.txt", "mine"}}));
    CHECK_EQ(findExisting().folder, options.folder);
    CHECK(findExisting().options.desktopShortcut && findExisting().options.startMenuShortcut);
}

// Cancels at every single progress call in turn: afterwards nothing may have changed.
static void checkCancelEverywhere(const Sandbox& box, const InstallOptions& options, const Bytes& payload) {
    const auto state = [&] {
        Snapshot all = box.registryEntries();
        all.erase(L"Software");                            // the root of everything; real ones always have it
        for (const wchar_t* folder : {L"programs", L"desktop", L"start"})
            for (const auto& [name, content] : filesIn(box.root / folder)) all[std::wstring(folder) + L":" + name] = content;
        return all;
    };
    const Snapshot before = state();
    int cancelled = 0;
    for (int stopAt = 1; stopAt < 100; ++stopAt) {
        int calls = 0;
        std::wstring error;
        if (install(options, payload, [&](double, const std::wstring&) { return ++calls < stopAt; }, error)) break;
        ++cancelled;
        CHECK_EQ(error, L"Cancelled.");
        CHECK(state() == before);
    }
    CHECK(cancelled >= 6 && cancelled < 98);
}

TEST(cancel_at_any_point_of_a_fresh_install) {
    Sandbox box;
    checkCancelEverywhere(box, defaultOptions(), pack(box, programFiles("1")));
    CHECK(get(box.app() / L"AtomPlayer.exe") == bytesOf("player 1"));
}

TEST(cancel_at_any_point_of_an_update) {
    Sandbox box;
    auto first = programFiles("1");
    first[L"old\\gone.txt"] = bytesOf("only in version 1");
    CHECK(installDefault(pack(box, first)));
    InstallOptions options = defaultOptions();
    options.openWith = options.desktopShortcut = false;
    checkCancelEverywhere(box, options, pack(box, programFiles("2")));
    CHECK(get(box.app() / L"AtomPlayer.exe") == bytesOf("player 2"));
}

TEST(uninstall_cancel_and_locked_file_put_everything_back) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    const Snapshot files = filesIn(box.app()), registry = box.registryEntries();
    std::wstring error;
    CHECK(!uninstall(box.app().wstring(), true, [](double f, const std::wstring&) { return f < 0.5; }, error));
    CHECK(filesIn(box.app()) == files && box.registryEntries() == registry);
    {
        const Handle lock(CreateFileW((box.app() / L"engine" / L"version.txt").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
        CHECK(!uninstall(box.app().wstring(), true, kNoProgress, error));
    }
    CHECK(error.find(L"in use") != error.npos);
    CHECK(filesIn(box.app()) == files && box.registryEntries() == registry);
    CHECK(fs::exists(box.desktopLink()));
}

TEST(folders_that_hold_other_things_get_a_subfolder) {
    Sandbox box;
    const auto at = [](const fs::path& p) { return installFolderFor(p.wstring()); };
    const fs::path busy = box.root / L"busy", fresh = box.root / L"fresh", empty = box.root / L"empty";
    put(busy / L"holiday.mp4", "mine");
    fs::create_directories(empty);
    CHECK_EQ(at(fresh), fresh.wstring());
    CHECK_EQ(at(fresh / L""), fresh.wstring());
    CHECK_EQ(at(empty), empty.wstring());
    CHECK_EQ(at(busy), (busy / L"Atom Player").wstring());
    CHECK_EQ(at(L"C:\\"), L"C:\\Atom Player");
    CHECK_EQ(at(L"C:/"), L"C:\\Atom Player");
    wchar_t* profile = nullptr;
    SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &profile);
    CHECK_EQ(installFolderFor(profile), std::wstring(profile) + L"\\Atom Player");
    CoTaskMemFree(profile);
    for (const wchar_t* bad : {L"", L"Atom Player", L"C:Atom", L"\\\\server\\share\\Atom", L"C:\\50%1\\Atom", L"\\Atom", L"C:\\Windows", L"c:\\windows\\System32\\Atom", L"\\\\?\\C:\\x", L"C:\\a*b", L"C:\\a\\CON\\b"})
        CHECK_EQ(installFolderFor(bad), L"");
    CHECK_EQ(installFolderFor(L"C:\\" + std::wstring(200, L'a')), L"");

    put(busy / L"install.ini", "[Other program]\nfile=holiday.mp4\n");              // somebody else's file of that name
    InstallOptions options;
    options.folder = busy.wstring();
    std::wstring error;
    const Bytes payload = pack(box, programFiles("1"));
    CHECK(install(options, payload, kNoProgress, error));
    CHECK(fs::exists(busy / L"Atom Player" / L"AtomPlayer.exe"));
    CHECK(filesIn(busy).contains(L"holiday.mp4") && !filesIn(busy).contains(L"AtomPlayer.exe"));
    CHECK_EQ(at(busy / L"Atom Player"), (busy / L"Atom Player").wstring());         // ours now: used as it is
    CHECK(!uninstall(busy.wstring(), false, kNoProgress, error));
    CHECK(uninstall((busy / L"Atom Player").wstring(), false, kNoProgress, error));
    CHECK(get(busy / L"holiday.mp4") == bytesOf("mine"));
    CHECK(!fs::exists(busy / L"Atom Player"));
    options.folder = L"C:\\Windows\\Atom Player";
    CHECK(!install(options, payload, kNoProgress, error) && !error.empty());
}

TEST(a_tampered_manifest_cannot_reach_out_of_the_folder) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    const fs::path precious = box.root / L"programs" / L"precious.txt";
    put(precious, "mine");
    std::ofstream(box.app() / L"install.ini", std::ios::app | std::ios::binary) << "file=..\\precious.txt\r\nfile=" << precious.string() << "\r\n";
    std::wstring error;
    CHECK(uninstall(box.app().wstring(), false, kNoProgress, error));
    CHECK(get(precious) == bytesOf("mine"));
}

TEST(an_interrupted_update_is_repaired) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    fs::rename(box.app() / L"AtomPlayer.exe", box.app() / L"AtomPlayer.exe.atom-old");               // cut off between the two moves
    put(box.app() / L"AtomPlayer.exe.new", "half");
    put(box.app() / L"engine" / L"version.txt.atom-old", "older");                                   // cut off before cleaning up
    CHECK(findExisting().found);                           // or a silent update would go to the default folder
    InstallOptions options;
    options.folder = box.app().wstring();
    std::wstring error;
    const Bytes payload = pack(box, programFiles("2"));
    CHECK(!install(options, payload, [](double f, const std::wstring&) { return f < 0.5; }, error));
    CHECK(get(box.app() / L"AtomPlayer.exe") == bytesOf("player 1"));
    CHECK(isCleanOfLeftovers(box.app()));
    CHECK(install(options, payload, kNoProgress, error));
    CHECK(get(box.app() / L"AtomPlayer.exe") == bytesOf("player 2"));
}

// Another program holds one file after the other, so the new ones stop being placed there for a second.
TEST(an_update_cut_off_anywhere_leaves_a_player_that_fits_its_engine) {
    Sandbox box;
    const auto older = programFiles("1");
    auto newer = programFiles("2");
    const Bytes newEngine = newer[L"engine\\libmpv-2.dll"] = noise(100'000, 8), newPlayer = newer[L"AtomPlayer.exe"];
    CHECK(installDefault(pack(box, older)));
    const Bytes payload = pack(box, newer);
    for (const auto& [name, content] : older) {
        const Handle inUse(CreateFileW((box.app() / name).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        bool done = true, mismatch = false;
        std::atomic<bool> finished{false};
        std::thread setup([&] {
            std::wstring error;
            done = install(defaultOptions(), payload, kNoProgress, error);
            finished = true;
        });
        for (; !finished; Sleep(5)) mismatch |= get(box.app() / L"AtomPlayer.exe") == newPlayer && get(box.app() / L"engine" / L"libmpv-2.dll") != newEngine;
        setup.join();
        CHECK(!done);
        if (mismatch) test::fail(__FILE__, __LINE__, "new player with the old engine while waiting for " + toUtf8(name));
    }
    for (const auto& [name, content] : older) CHECK(get(box.app() / name) == content);
    CHECK(installDefault(payload));
    for (const auto& [name, content] : newer) CHECK(get(box.app() / name) == content);
}

TEST(an_update_needs_an_installed_copy) {
    Sandbox box;
    const Bytes payload = pack(box, programFiles("1"));
    const auto refuses = [&] {
        InstallOptions options = defaultOptions();
        options.update = true;
        std::wstring error;
        CHECK(!install(options, payload, kNoProgress, error));
        CHECK(!error.empty());
        CHECK(!fs::exists(box.app()) && !fs::exists(box.desktopLink()) && !fs::exists(box.startLink()));
    };
    refuses();
    CHECK(box.registryEntries().empty());
    CHECK(installDefault(payload));
    std::wstring error;
    CHECK(uninstall(box.app().wstring(), false, kNoProgress, error));               // a setup that comes too late brings nothing back
    refuses();
    CHECK(box.registryEntries() == Snapshot({{L"Software", "key"}}));
}

TEST(an_update_never_goes_back_a_version) {
    Sandbox box;
    const Bytes payload = pack(box, programFiles("1"));
    CHECK(installDefault(payload));
    InstallOptions options = defaultOptions();
    std::wstring error;
    const Version own = appVersion();
    for (const Version newer : {Version(own.major, own.minor, own.patch + 1), Version(own.major, own.minor + 1, 0), Version(own.major + 1, 0, 0), Version(999, 0, 0)}) {
        box.setText(L"Software\\AtomPlayer", L"Version", fromUtf8(toString(newer)));
        options.update = true;
        CHECK(!install(options, pack(box, programFiles("2")), kNoProgress, error));
        CHECK(error.find(L"newer") != error.npos);
        CHECK(get(box.app() / L"AtomPlayer.exe") == bytesOf("player 1") && findExisting().version == newer);
    }
    options.update = false;                                // by hand it is the user's decision
    CHECK(install(options, payload, kNoProgress, error));
}

// tests/data/v1: files.txt names what the setup of 1.0.0 brought, settings.ini was written by 1.0.0 itself.
const fs::path kFirstVersion = fs::path(ATOM_ROOT) / L"tests" / L"data" / L"v1";

TEST(an_update_from_1_0_0_brings_the_new_files) {
    Sandbox box;
    const Snapshot registry = box.registryEntries();
    std::map<std::wstring, Bytes> first, second;
    std::ifstream list(kFirstVersion / L"files.txt");
    for (std::string name; std::getline(list, name);) first[fromUtf8(name)] = bytesOf("1.0.0 " + name);
    CHECK_EQ(first.size(), size_t{11});
    // As scripts/package.ps1 puts them together
    for (const wchar_t* name : {L"AtomPlayer.exe", L"Uninstall.exe", L"atom-file.ico", L"engine\\libmpv-2.dll", L"engine\\version.txt",
                                L"licenses\\THIRD-PARTY-NOTICES.txt", L"licenses\\ENGINE.txt"})
        second[name] = bytesOf("new " + toUtf8(name));
    for (const auto& entry : fs::directory_iterator(fs::path(ATOM_ROOT) / L"licenses")) second[L"licenses\\" + entry.path().filename().wstring()] = get(entry.path());
    CHECK(second.contains(L"licenses\\OFL-Inter.txt") && !first.contains(L"licenses\\OFL-Inter.txt"));

    InstallOptions options = defaultOptions();
    options.openWith = false;
    std::wstring error;
    CHECK(install(options, pack(box, first), kNoProgress, error));
    for (const auto& [name, content] : first) CHECK(get(box.app() / name) == content);
    box.setText(L"Software\\AtomPlayer", L"Version", L"1.0.0");
    fs::remove(box.desktopLink());                         // the user did not want it after all
    const Bytes settings = get(kFirstVersion / L"settings.ini");
    put(settingsFile(), settings);

    InstallOptions update = defaultOptions();
    update.update = true;
    CHECK(install(update, pack(box, second), kNoProgress, error));
    CHECK(error.empty());
    std::map<std::wstring, Bytes> there;
    for (const auto& entry : fs::recursive_directory_iterator(box.app()))
        if (!entry.is_directory()) there[fs::relative(entry.path(), box.app()).wstring()] = get(entry.path());
    CHECK_EQ(there.erase(L"install.ini"), size_t{1});       // the list for removing it
    CHECK(there == second);                                // all of the new, nothing of the old
    CHECK(!fs::exists(box.desktopLink()) && fs::exists(box.startLink()));
    const ExistingInstall existing = findExisting();
    CHECK(existing.version == appVersion() && !existing.options.desktopShortcut && existing.options.startMenuShortcut && !existing.options.openWith);
    CHECK_EQ(box.text(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\AtomPlayer", L"DisplayVersion"), fromUtf8(toString(appVersion())));
    CHECK(get(settingsFile()) == settings);

    CHECK(uninstall(box.app().wstring(), true, kNoProgress, error));
    CHECK(!fs::exists(box.app()) && !fs::exists(box.startLink()) && !fs::exists(settingsFile()));
    Snapshot after = box.registryEntries();
    after.erase(L"Software");
    CHECK(after == registry);
}

TEST(settings_of_1_0_0_are_read) {
    const Settings s = loadSettings((kFirstVersion / L"settings.ini").wstring());
    CHECK_EQ(s.audio.volume, 55);
    CHECK(s.audio.eqEnabled);
    CHECK_EQ(s.audio.preampDb, -3.5);
    const std::array<double, kEqBands> bands{6, 4.5, 3, 1.5, 0, 0, -1.5, -3, 4.5, 6};
    CHECK(s.audio.bandsDb == bands);
    CHECK(s.windowX == 140 && s.windowY == 90 && s.windowW == 1100 && s.windowH == 700 && !s.maximized);
    CHECK(!s.autoUpdate);
    CHECK(bytesOf(writeSettings(s)) == get(kFirstVersion / L"settings.ini"));          // and written the same way
}

TEST(only_one_setup_at_a_time_and_only_with_a_player_inside) {
    Sandbox box;
    const Bytes payload = pack(box, programFiles("1"));
    std::wstring error;
    {
        const Handle other(CreateMutexW(nullptr, FALSE, L"Local\\AtomPlayer.Setup"));
        CHECK(!install(defaultOptions(), payload, kNoProgress, error));
        CHECK(error.find(L"Another") != error.npos);
    }
    CHECK(installDefault(payload));
    CHECK(!install(defaultOptions(), pack(box, {{L"readme.txt", bytesOf("no player")}}), kNoProgress, error));
    CHECK(!install(defaultOptions(), {}, kNoProgress, error));
    CHECK(get(box.app() / L"AtomPlayer.exe") == bytesOf("player 1"));
}

TEST(a_running_player_is_closed_first) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    const Handle other(startPlayer(box.root / L"another copy" / L"AtomPlayer.exe", L"polite"));
    const Handle player(startPlayer(box.app() / L"AtomPlayer.exe", L"polite"));
    CHECK(installDefault(pack(box, programFiles("2"))));
    CHECK(!isRunning(player));
    CHECK(isRunning(other));                               // a copy somewhere else is none of our business
    CHECK(get(box.app() / L"AtomPlayer.exe") == bytesOf("player 2"));
    stop(other);
}

TEST(a_player_that_stays_open_stops_the_install) {
    Sandbox box;
    const Bytes payload = pack(box, programFiles("2"));
    CHECK(installDefault(pack(box, programFiles("1"))));
    const Handle player(startPlayer(box.app() / L"AtomPlayer.exe", L"stubborn"));
    const Snapshot before = filesIn(box.app());
    std::wstring error;
    CHECK(!install(defaultOptions(), payload, kNoProgress, error));
    CHECK(error.find(L"still open") != error.npos);
    CHECK(!uninstall(box.app().wstring(), false, kNoProgress, error));
    CHECK(!install(defaultOptions(), payload, [](double, const std::wstring&) { return false; }, error));
    CHECK_EQ(error, L"Cancelled.");
    CHECK(isRunning(player));                              // never killed
    CHECK(filesIn(box.app()) == before);
    stop(player);
}

TEST(an_open_player_is_left_alone_if_asked) {
    Sandbox box;
    const Bytes payload = pack(box, programFiles("2"));
    CHECK(installDefault(pack(box, programFiles("1"))));
    const Handle player(startPlayer(box.app() / L"AtomPlayer.exe", L"polite"));
    InstallOptions options = defaultOptions();
    options.update = true;
    options.closePlayer = false;
    std::wstring error;
    CHECK(!install(options, payload, kNoProgress, error));
    CHECK(error.find(L"still open") != error.npos);
    CHECK(isRunning(player));
    stop(player);
    CHECK(install(options, payload, kNoProgress, error));
    CHECK(get(box.app() / L"AtomPlayer.exe") == bytesOf("player 2"));
}

TEST(a_running_helper_does_not_stop_an_update) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    const Handle helper(startPlayer(box.app() / L"AtomPlayer.exe", L"helper"));
    CHECK(installDefault(pack(box, programFiles("2"))));
    CHECK(isRunning(helper));
    CHECK(get(box.app() / L"AtomPlayer.exe") == bytesOf("player 2"));
    CHECK(isCleanOfLeftovers(box.app()));                  // the running file went to the temp folder
    stop(helper);
}

TEST(the_uninstaller_can_remove_itself) {
    Sandbox box;
    CHECK(installDefault(pack(box, programFiles("1"))));
    const Handle uninstaller(startCopy(box.app() / L"Uninstall.exe", L"--uninstall-self"));
    REQUIRE(uninstaller);
    CHECK_EQ(WaitForSingleObject(uninstaller.get(), 10'000), DWORD{WAIT_OBJECT_0});
    DWORD code = 99;
    GetExitCodeProcess(uninstaller.get(), &code);
    CHECK_EQ(code, DWORD{0});
    CHECK(!fs::exists(box.app()));
}

TEST(launch_starts_the_player_in_its_folder) {
    Sandbox box;
    CHECK(!launch((box.root / L"nothing").wstring()));
    SetEnvironmentVariableW(L"ATOM_SETUP_TEST_LEAVE_A_MARK", L"1");
    const Handle first(startCopy(box.app() / L"AtomPlayer.exe", L""));              // puts the file there
    WaitForSingleObject(first.get(), 5000);
    fs::remove(box.app() / L"mark");
    CHECK(launch(box.app().wstring()));
    for (int i = 0; i < 100 && !fs::exists(box.app() / L"mark"); ++i) Sleep(50);
    SetEnvironmentVariableW(L"ATOM_SETUP_TEST_LEAVE_A_MARK", nullptr);
    CHECK(fs::exists(box.app() / L"mark"));
    Sleep(200);                                            // let it exit before the folder is deleted
}

#include "setup_security.inl"

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "--player" && argc == 4) return actAsPlayer(argv[2], argv[3]);
    if (mode == "--loaded-dlls") return reportLoadedDlls(argc > 2);
    if (mode == "--private-copy" && argc == 3) return actAsPrivateCopy(argv[2]);
    if (GetEnvironmentVariableW(L"ATOM_SETUP_TEST_LEAVE_A_MARK", nullptr, 0)) {     // a relative name, to prove the current folder
        const Handle file(CreateFileW(L"mark", GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
        return file ? 0 : 1;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    fs::create_directories(scratchRoot() / L"temp");       // running files that were replaced end up in the temp folder
    SetEnvironmentVariableW(L"TMP", (scratchRoot() / L"temp").c_str());
    const int result = mode == "--uninstall-self" ? uninstallSelf() : test::run(argc, argv);
    std::error_code ignored;
    fs::current_path(scratchRoot().parent_path(), ignored);
    fs::remove_all(scratchRoot(), ignored);
    CoUninitialize();
    return result;
}
