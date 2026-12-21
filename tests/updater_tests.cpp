// The updater against tests/feed_server.py on 127.0.0.1: one genuine update, and many that must be refused.
// Usage: updater_tests [part of a test name] | --check-release <folder with a signed release of this version>
// Started with /S this program plays the setup and writes down how it was called.
#include <windows.h>
#include <winioctl.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <thread>

#include "check.h"
#include "core/format.h"
#include "core/log.h"
#include "core/settings.h"
#include "core/update_keys.h"
#include "engine/http_get.h"
#include "engine/update_store.h"
#include "engine/updater.h"
#include "signing.h"

using namespace atom;
namespace fs = std::filesystem;
using Stage = UpdateStatus::Stage;

namespace {

// Read from the running image, so a setup that was swapped on disk cannot pass for the genuine one.
constexpr std::string_view kIdentityMark = "SETUP-IDENTITY:", kGenuine = "genuine";
volatile char g_identity[] = "SETUP-IDENTITY:genuine";

constexpr wchar_t kRecordVariable[] = L"ATOM_TEST_RECORD";
constexpr UINT kNotify = WM_APP + 1;
constexpr const char* kStageNames[] = {"idle", "checking", "up-to-date", "available", "downloading", "ready", "failed"};

// ---- files and processes ----

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

void writeFile(const fs::path& path, std::string_view text) { std::ofstream(path, std::ios::binary) << text; }

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) out.push_back(line);
    return out;
}

std::wstring ownPath() {
    wchar_t path[1024];
    return std::wstring(path, GetModuleFileNameW(nullptr, path, 1024));
}

class ChildProcess {                             // ends with this object, and with this program
public:
    explicit ChildProcess(std::wstring command, HANDLE output = nullptr) {
        static const HANDLE job = [] {
            const HANDLE all = CreateJobObjectW(nullptr, nullptr);
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(all, JobObjectExtendedLimitInformation, &limits, sizeof limits);
            return all;
        }();
        STARTUPINFOW startup{.cb = sizeof startup};
        if (output) {
            startup.dwFlags = STARTF_USESTDHANDLES;
            startup.hStdOutput = startup.hStdError = output;
        }
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, output != nullptr, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr,
                            &startup, &process))
            return;
        AssignProcessToJobObject(job, process.hProcess);
        ResumeThread(process.hThread);
        CloseHandle(process.hThread);
        process_ = update::Handle(process.hProcess);
    }
    ~ChildProcess() { kill(); }
    void kill() {
        if (!process_) return;
        TerminateProcess(process_.get(), 9);
        WaitForSingleObject(process_.get(), 5000);
    }
    bool finished(DWORD ms) const { return process_ && WaitForSingleObject(process_.get(), ms) == WAIT_OBJECT_0; }
private:
    update::Handle process_;
};

void makeJunction(const fs::path& link, const fs::path& target) {
    const ChildProcess process(L"cmd.exe /d /c mklink /J \"" + link.wstring() + L"\" \"" + target.wstring() + L"\"");
    CHECK(process.finished(10'000));
    CHECK(GetFileAttributesW(link.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT);
}

// ---- setups and manifests ----

int actAsSetup() {
    wchar_t folder[1024], record[1024];
    const DWORD folderLength = GetCurrentDirectoryW(1024, folder);
    GetEnvironmentVariableW(kRecordVariable, record, 1024);
    std::string identity;
    for (size_t i = kIdentityMark.size(); g_identity[i]; ++i) identity += g_identity[i];
    const std::string line = identity + "|" + toUtf8(GetCommandLineW()) + "|" + toUtf8({folder, folderLength}) + "\n";
    const update::Handle file(CreateFileW(record, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr));
    DWORD written;
    return file && WriteFile(file.get(), line.data(), static_cast<DWORD>(line.size()), &written, nullptr) ? 0 : 1;
}

// This program as a setup: the genuine one, or one that somebody else would like to run.
std::string stubSetup(std::string identity = std::string(kGenuine)) {
    std::string image = readFile(ownPath());
    const size_t at = image.find(std::string(kIdentityMark) + std::string(kGenuine));
    CHECK(at != image.npos);
    identity.resize(kGenuine.size(), '\0');
    return image.replace(at + kIdentityMark.size(), identity.size(), identity);
}

std::string plainSetup(size_t bytes = 300'000) {
    static std::mt19937 random(3);
    std::string data(bytes, '\0');
    for (char& c : data) c = static_cast<char>(random());
    return data;
}

const test::SigningKey& key() { static const test::SigningKey k; return k; }
std::span<const PublicKey> keys() { return {&key().publicKey, 1}; }

std::string hashOf(std::string_view data) {
    Sha256 hash;
    Sha256Digest digest{};
    hash.add(data.data(), data.size());
    hash.finish(digest);
    return toHex(digest);
}

std::string manifestFor(const std::string& version, std::string_view setup, const test::SigningKey& signer = key()) {
    return signer.signManifest(test::manifestText(version, setup.size(), hashOf(setup)));
}

bool storeHoldsGenuine(Version version) {
    const auto store = update::Store::open();
    const update::Handle never(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    return store && store->openGenuine(version, keys(), never.get());
}

// Counted from the running version, so that the next release passes these tests too.
Version later(int patches) { Version v = appVersion(); v.patch += patches; return v; }
const Version kNextVersion = later(1);
const std::string kNext = toString(kNextVersion), kAfterNext = toString(later(2)), kFarAhead = toString({appVersion().major + 1, 0, 0});

std::vector<std::string> pairOf(Version version) { return {manifestFileName(version), setupFileName(version)}; }       // as the folder lists it
const std::vector<std::string> kPair = pairOf(kNextVersion), kPart = {kPair[1] + ".part"};

// ---- what is on offer ----

class Feed {                                     // tests/feed_server.py with its folder
public:
    Feed() : folder_(fs::temp_directory_path() / (L"atom feed " + std::to_wstring(GetCurrentProcessId()))) {
        fs::create_directories(folder_);
        wchar_t python[MAX_PATH];
        if (!SearchPathW(nullptr, L"python.exe", nullptr, MAX_PATH, python, nullptr)) return;
        SECURITY_ATTRIBUTES inheritable{sizeof inheritable, nullptr, TRUE};
        HANDLE read = nullptr, write = nullptr;
        CreatePipe(&read, &write, &inheritable, 0);
        SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
        const update::Handle in(read);
        {
            const update::Handle out(write);
            server_ = std::make_unique<ChildProcess>(L"\"" + std::wstring(python) + L"\" \"" + fromUtf8(ATOM_ROOT "/tests/feed_server.py") +
                                                     L"\" \"" + folder_.wstring() + L"\"", write);
        }
        char text[16]{};
        DWORD got = 0;
        if (ReadFile(read, text, sizeof text - 1, &got, nullptr)) port_ = std::atoi(text);
    }
    ~Feed() {
        server_.reset();
        std::error_code ignored;
        fs::remove_all(folder_, ignored);
    }
    bool runs() const { return port_ != 0; }
    std::wstring url(const std::string& faults = {}) const { return L"http://127.0.0.1:" + std::to_wstring(port_) + L"/latest?" + fromUtf8(faults); }

    void clear() const {
        for (const auto& file : fs::directory_iterator(folder_)) fs::remove(file.path());
    }
    void put(const std::string& name, std::string_view data) const { writeFile(folder_ / name, data); }
    void publish(const std::string& version, const std::string& setup) const {
        put("AtomPlayer-Setup-" + version + ".exe", setup);
        put("AtomPlayer-" + version + ".update", manifestFor(version, setup));
    }
    std::vector<std::string> requests() const { return lines(readFile(folder_ / "requests.log")); }
    int requestsFor(std::string_view part) const {
        const auto all = requests();
        return static_cast<int>(std::count_if(all.begin(), all.end(), [&](const std::string& line) { return line.substr(0, line.find(" | ")).find(part) != line.npos; }));
    }
private:
    fs::path folder_;
    std::unique_ptr<ChildProcess> server_;
    int port_ = 0;
};

Feed* g_feed = nullptr;

// ---- one player ----

class Player {
public:
    explicit Player(const fs::path& data) : data_(data) {
        fs::create_directories(data);
        setDataRoot(data.wstring());
        log::open((data / "log.txt").wstring());
        WNDCLASSW type{};
        type.lpfnWndProc = [](HWND window, UINT message, WPARAM w, LPARAM l) -> LRESULT {
            if (message != kNotify) return DefWindowProcW(window, message, w, l);
            reinterpret_cast<Player*>(GetWindowLongPtrW(window, GWLP_USERDATA))->updater->pump();
            return 0;
        };
        type.lpszClassName = L"AtomUpdaterTest";
        RegisterClassW(&type);
        window_ = CreateWindowExW(0, type.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
        SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
    ~Player() {
        close();
        DestroyWindow(window_);
        log::open(L"");
    }

    void start(const std::wstring& feed, std::span<const PublicKey> trusted = keys()) {
        updater = std::make_unique<Updater>();
        updater->start(window_, kNotify, &settings, [this] { seen.push_back(updater->status()); }, feed, trusted);
    }
    void close() {
        updater.reset();
        seen.clear();
        for (MSG message; PeekMessageW(&message, window_, 0, 0, PM_REMOVE);) {}
    }

    // Handles messages meanwhile. False after the time limit.
    bool waitUntil(const std::function<bool()>& done, DWORD ms = 15'000) {
        const ULONGLONG end = GetTickCount64() + ms;
        while (!done()) {
            const ULONGLONG now = GetTickCount64();
            if (now >= end) return false;
            MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(std::min<ULONGLONG>(end - now, 20)), QS_ALLINPUT);
            for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&message);
        }
        return true;
    }
    void idle(DWORD ms) { waitUntil([] { return false; }, ms); }
    bool waitFor(std::initializer_list<Stage> stages, DWORD ms = 15'000) {
        return waitUntil([&] { return std::find(stages.begin(), stages.end(), updater->status().stage) != stages.end(); }, ms);
    }
    bool checkAndWait() {                        // until the question has its answer
        seen.clear();
        updater->checkNow();
        return waitUntil([&] { return std::any_of(seen.begin(), seen.end(), [](const UpdateStatus& s) { return !s.message.empty(); }); });
    }

    HWND window() const { return window_; }
    const UpdateStatus& status() const { return updater->status(); }
    fs::path updates() const { return data_ / "updates"; }
    std::vector<std::string> files() const {
        std::vector<std::string> names;
        std::error_code none;
        for (const auto& file : fs::directory_iterator(updates(), none)) names.push_back(toUtf8(file.path().filename().wstring()));
        std::sort(names.begin(), names.end());
        return names;
    }
    std::string reason() const {                 // of the last failure, from the log
        const std::string log = readFile(data_ / "log.txt"), mark = " update error=";
        const size_t at = log.rfind(mark);
        return at == log.npos ? "" : log.substr(at + mark.size(), log.find('\n', at) - at - mark.size());
    }

    Settings settings;
    std::unique_ptr<Updater> updater;
    std::vector<UpdateStatus> seen;
private:
    fs::path data_;
    HWND window_;
};

class Sandbox {                                  // an empty folder and an empty feed for one test
public:
    Sandbox() : folder_(fs::temp_directory_path() / (L"atom updater t\u00E9st " + std::to_wstring(GetCurrentProcessId()))) {
        removeAll();
        fs::create_directories(folder_);
        g_feed->clear();
        SetEnvironmentVariableW(kRecordVariable, record().c_str());
    }
    ~Sandbox() {
        setDataRoot(L"");
        removeAll();
    }
    fs::path path(const std::string& name) const { return folder_ / fromUtf8(name); }
    fs::path data() const { return path("data"); }

    std::vector<std::string> launches(size_t expected) const {               // waits for as many; give it time to see too many
        for (int i = 0; i < 400 && lines(readFile(record())).size() < expected; ++i) Sleep(25);
        Sleep(50);
        return lines(readFile(record()));
    }
private:
    fs::path record() const { return path("record.txt"); }
    void removeAll() const {                     // a stub setup may still be ending
        std::error_code error;
        for (int i = 0; i < 100; ++i) {
            fs::remove_all(folder_, error);
            if (!fs::exists(folder_)) return;
            Sleep(50);
        }
    }
    fs::path folder_;
};

void makeReady(Player& player) {
    g_feed->publish(kNext, stubSetup());
    player.start(g_feed->url());
    CHECK(player.checkAndWait());
    CHECK_EQ(player.status().stage, Stage::Ready);
}

// Nothing in a request tells one user from another.
bool isAnonymous(const std::string& request) {
    std::vector<std::string> headers;
    for (size_t at = request.find(" | "); at != request.npos; at = request.find(" | ", at + 3)) {
        const std::string header = request.substr(at + 3, request.find(" | ", at + 3) - at - 3);
        headers.push_back(header.starts_with("Host: 127.0.0.1:") ? "Host" : header);
    }
    std::sort(headers.begin(), headers.end());
    return headers == std::vector<std::string>{"Connection: Keep-Alive", "Host", "User-Agent: AtomPlayer"};
}

}  // namespace

// ---- the good case ----

TEST(update_is_found_downloaded_and_started) {
    const Sandbox box;
    Player player(box.data());
    g_feed->publish(kNext, stubSetup());
    player.start(g_feed->url());
    REQUIRE(player.checkAndWait());
    CHECK_EQ(player.status().stage, Stage::Ready);
    CHECK_EQ(player.status().newVersion, kNext);
    CHECK_EQ(player.status().message, L"Atom Player " + fromUtf8(kNext) + L" is ready to install.");
    CHECK(player.files() == kPair);
    CHECK(std::abs(player.settings.lastUpdateCheck - static_cast<int64_t>(std::time(nullptr))) <= 5);
    int withMessage = 0;
    double progress = 0;
    for (const UpdateStatus& status : player.seen) {
        withMessage += !status.message.empty();
        CHECK(status.progress >= progress && status.progress <= 1);
        progress = status.progress;
    }
    CHECK_EQ(withMessage, 1);                            // one answer to one question

    const auto requests = g_feed->requests();
    REQUIRE(requests.size() == 3);
    CHECK(requests[0].starts_with("/latest?"));
    CHECK(requests[1].starts_with("/download/v" + kNext + "/" + kPair[0]));
    CHECK(requests[2].starts_with("/download/v" + kNext + "/" + kPair[1]));
    for (const std::string& request : requests) {
        CHECK(isAnonymous(request));
        if (!isAnonymous(request)) std::printf("  %s\n", request.c_str());
    }

    const std::wstring setup = (player.updates() / kPair[1]).wstring();
    CHECK(player.updater->launchInstaller(true));
    const auto launches = box.launches(1);
    REQUIRE(launches.size() == 1);
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    CHECK_EQ(launches[0], "genuine|\"" + toUtf8(setup) + "\" /S /UPDATE /RELAUNCH|" + toUtf8(system));
    CHECK_EQ(player.settings.failedUpdate, kNext);
    CHECK_EQ(player.settings.failedUpdateCount, 1);
    CHECK_EQ(loadSettings(settingsFile()).failedUpdateCount, 1);          // already on disk
}

// A copy that is not the installed one: an update would replace something else.
TEST(a_copy_that_only_tells_fetches_and_starts_nothing) {
    const Sandbox box;
    {
        Player player(box.data());
        makeReady(player);                                   // the installed copy has the setup already
    }
    Player player(box.data());
    player.updater = std::make_unique<Updater>();
    player.updater->onlyTell();
    player.updater->start(player.window(), kNotify, &player.settings, [&] { player.seen.push_back(player.status()); }, g_feed->url(), keys());
    REQUIRE(player.checkAndWait());
    CHECK_EQ(player.status().stage, Stage::Available);
    CHECK_EQ(player.status().message, L"Atom Player " + fromUtf8(kNext) + L" is available.");
    const size_t requests = g_feed->requests().size();
    player.updater->download();
    player.idle(1000);
    CHECK_EQ(player.status().stage, Stage::Available);
    CHECK_EQ(g_feed->requests().size(), requests);
    CHECK(!player.updater->launchInstaller(true));
    CHECK(player.files() == kPair);
    CHECK(box.launches(0).empty());
}

TEST(start_without_relaunch) {
    const Sandbox box;
    Player player(box.data());
    player.settings.failedUpdate = toString(later(9));                 // another version's failures do not count
    player.settings.failedUpdateCount = 2;
    CHECK(!Updater().launchInstaller(false));
    g_feed->publish(kNext, stubSetup());
    player.start(g_feed->url());
    CHECK(!player.updater->launchInstaller(false));          // nothing ready yet
    REQUIRE(player.checkAndWait());
    CHECK(player.updater->launchInstaller(false));
    const auto launches = box.launches(1);
    REQUIRE(launches.size() == 1);
    CHECK(launches[0].find(".exe\" /S /UPDATE|") != std::string::npos);
    CHECK_EQ(player.settings.failedUpdateCount, 1);
}

TEST(nothing_newer) {
    const std::string setup = plainSetup(), current = toString(appVersion());
    const std::map<std::string, std::function<void()>> feeds = {
        {"no release at all (404)", [] {}},
        {"this version", [&] { g_feed->publish(current, setup); }},
        {"an older version", [&] { g_feed->publish("0.0.1", setup); }},
        {"a setup that is not signed yet", [&] { g_feed->put(kPair[1], setup); }},
    };
    for (const auto& [name, prepare] : feeds) {
        const Sandbox box;
        Player player(box.data());
        prepare();
        player.start(g_feed->url());
        REQUIRE(player.checkAndWait());
        CHECK_EQ(player.status().stage, Stage::UpToDate);
        CHECK_EQ(player.status().message, L"Atom Player " + fromUtf8(current) + L" is up to date.");
        CHECK_EQ(g_feed->requestsFor("/download/"), 0);
        CHECK(player.settings.lastUpdateCheck > 0);
    }
}

TEST(without_automatic_updates_it_waits_for_a_click) {
    const Sandbox box;
    Player player(box.data());
    player.settings.autoUpdate = false;
    g_feed->publish(kNext, plainSetup());
    player.start(g_feed->url());
    REQUIRE(player.checkAndWait());
    CHECK_EQ(player.status().stage, Stage::Available);
    CHECK_EQ(player.status().message, L"Atom Player " + fromUtf8(kNext) + L" is available.");
    player.idle(300);
    CHECK_EQ(g_feed->requestsFor(".exe"), 0);
    CHECK(player.files().empty());
    CHECK(!player.updater->launchInstaller(false));
    player.updater->download();
    REQUIRE(player.waitFor({Stage::Ready, Stage::Failed}));
    CHECK_EQ(player.status().stage, Stage::Ready);
    CHECK(player.files() == kPair);
}

TEST(download_tries_again_after_a_failure) {
    const Sandbox box;
    Player player(box.data());
    g_feed->publish(kNext, plainSetup(5'000'000));
    g_feed->put(kPair[0], "not yet uploaded");
    player.start(g_feed->url());
    REQUIRE(player.checkAndWait());
    CHECK_EQ(player.status().stage, Stage::Failed);
    g_feed->publish(kNext, plainSetup(5'000'000));
    player.seen.clear();
    for (int click = 0; click < 3; ++click) player.updater->download();      // an impatient user
    CHECK(player.waitFor({Stage::Downloading}));
    player.updater->download();
    CHECK(player.waitFor({Stage::Ready}));
    player.idle(300);
    CHECK_EQ(std::count_if(player.seen.begin(), player.seen.end(), [](const UpdateStatus& s) { return s.stage == Stage::Ready; }), 1);
    CHECK_EQ(g_feed->requestsFor(".exe"), 1);
}

TEST(redirects_like_github) {
    for (const char* faults : {"feed=hops-5", "manifest=hops-5", "setup=hops-5"}) {
        const Sandbox box;
        Player player(box.data());
        g_feed->publish(kNext, plainSetup());
        player.start(g_feed->url(faults));
        REQUIRE(player.checkAndWait());
        CHECK_EQ(player.status().stage, Stage::Ready);
        CHECK_EQ(g_feed->requests().size(), size_t{8});
    }
}

// ---- refusals ----

struct Refusal { const char* name; const char* faults; const char* reason; bool setupRequested; std::function<void()> prepare; };

TEST(refusals) {
    const std::string setup = plainSetup(), other = plainSetup();
    const auto put = [](const std::string& version, std::string_view setupBytes, std::string_view manifest) {
        g_feed->put("AtomPlayer-Setup-" + version + ".exe", setupBytes);
        g_feed->put("AtomPlayer-" + version + ".update", manifest);
    };
    const auto genuine = [&] { g_feed->publish(kNext, setup); };
    const Refusal all[] = {
        {"one changed byte in the setup", "", "damaged", true, [&] {
            std::string changed = setup;
            changed[setup.size() / 2] ^= 1;
            put(kNext, changed, manifestFor(kNext, setup)); }},
        {"another setup, manifest edited to match", "", "not-genuine", false, [&] {
            std::string manifest = manifestFor(kNext, setup);
            manifest.replace(manifest.find("sha256=") + 7, 64, hashOf(other));
            put(kNext, other, manifest); }},
        {"a manifest signed by another key", "", "not-genuine", false, [&] {
            const test::SigningKey stranger;
            put(kNext, other, manifestFor(kNext, other, stranger)); }},
        {"an unsigned manifest", "", "not-genuine", false, [&] { put(kNext, other, test::manifestText(kNext, other.size(), hashOf(other))); }},
        {"an old genuine pair under a newer tag", "", "not-genuine", false, [&] { put(kFarAhead, setup, manifestFor(kNext, setup)); }},
        {"this very version under a newer tag", "", "not-genuine", false, [&] { put(kFarAhead, setup, manifestFor(toString(appVersion()), setup)); }},
        {"a newer genuine pair under an older tag", "", "not-genuine", false, [&] { put(kNext, setup, manifestFor(kAfterNext, setup)); }},
        {"GitHub names another size", "size=1234", "not-genuine", false, genuine},
        {"a setup longer than signed", "", "not-genuine", false, [&] { put(kNext, setup + "more", manifestFor(kNext, setup)); }},
        {"more bytes than announced", "setup=larger", "damaged", true, genuine},
        {"a transfer that breaks off", "setup=truncate", "offline", true, genuine},
        {"a setup that never ends", "setup=endless", "damaged", true, genuine},
        {"a manifest that never ends", "manifest=endless", "bad-answer", false, genuine},
        {"a feed that never ends", "feed=endless", "bad-answer", false, genuine},
        {"50 MB of JSON", "feed=huge", "bad-answer", false, genuine},
        {"a 50 MB manifest", "manifest=huge", "bad-answer", false, genuine},
        {"garbage instead of JSON", "feed=garbage", "bad-answer", false, genuine},
        {"garbage instead of the manifest", "manifest=garbage", "not-genuine", false, genuine},
        {"half the JSON", "feed=truncate", "offline", false, genuine},
        {"half the manifest", "manifest=truncate", "offline", false, genuine},
        {"feed: 500", "feed=500", "bad-answer", false, genuine},
        {"manifest: 404", "manifest=404", "bad-answer", false, genuine},
        {"manifest: 500", "manifest=500", "bad-answer", false, genuine},
        {"setup: 404", "setup=404", "bad-answer", true, genuine},
        {"setup: 500", "setup=500", "bad-answer", true, genuine},
        {"feed sent to a foreign host", "feed=foreign", "bad-answer", false, genuine},
        {"manifest sent to a foreign host", "manifest=foreign", "bad-answer", false, genuine},
        {"setup sent to a foreign host", "setup=foreign", "bad-answer", true, genuine},
        {"setup sent to http instead of https", "setup=plain", "bad-answer", true, genuine},
        {"setup sent to a local file", "setup=file", "bad-answer", true, genuine},
        {"setup sent to a relative address", "setup=relative", "bad-answer", true, genuine},
        {"feed redirected in circles", "feed=loop", "bad-answer", false, genuine},
        {"setup redirected in circles", "setup=loop", "bad-answer", true, genuine},
        {"six redirects", "setup=hops-6", "bad-answer", true, genuine},
    };
    for (const Refusal& refusal : all) {
        const int before = test::failures;
        const Sandbox box;
        Player player(box.data());
        refusal.prepare();
        player.start(g_feed->url(refusal.faults));
        const double started = log::nowMs();
        CHECK(player.checkAndWait());
        const double took = log::nowMs() - started;
        CHECK_EQ(player.status().stage, Stage::Failed);
        CHECK(!player.status().message.empty());
        CHECK_EQ(player.reason(), refusal.reason);
        CHECK(player.files().empty());                       // nothing left behind
        CHECK_EQ(g_feed->requestsFor(".exe") > 0, refusal.setupRequested);
        CHECK(g_feed->requests().size() <= 8);               // no more than five redirects
        CHECK(!player.updater->launchInstaller(false));
        std::printf("  %s %s (%.0f ms)\n", test::failures == before ? "refused:" : "PROBLEM:", refusal.name, took);
    }
}

TEST(transfers_have_a_time_limit) {
    const Sandbox box;
    g_feed->publish(kNext, plainSetup(20'000'000));
    const update::Handle never(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    const update::HttpClient client(never.get(), true);
    for (const char* fault : {"silent", "slow"}) {           // nothing at all, or just enough to look alive
        const std::string url = toUtf8(g_feed->url());
        std::string body;
        const double before = log::nowMs();
        CHECK_EQ(client.get(url.substr(0, url.find("latest")) + kPair[1] + "?fault=" + fault, 20'000'000, 1, body), update::Fetch::Unreachable);
        CHECK_NEAR(log::nowMs() - before, 1000, 300);
        CHECK(body.size() < 20'000'000);
    }
}

TEST(only_a_loopback_test_feed) {
    const Sandbox box;
    for (const wchar_t* feed : {L"http://example.com/latest", L"https://api.github.com/x", L"https://127.0.0.1/", L"http://127.0.0.1.evil.example/",
                                L"file:///C:/x", L"x"}) {
        Player player(box.data());
        player.start(feed);
        player.updater->checkNow();
        player.idle(200);
        CHECK_EQ(player.status().stage, Stage::Idle);
        CHECK(player.seen.empty());
    }
}

TEST(built_in_keys_refuse_updates_made_here) {
    const Sandbox box;
    Player player(box.data());
    g_feed->publish(kNext, plainSetup());
    player.start(g_feed->url(), {});
    REQUIRE(player.checkAndWait());
    CHECK_EQ(player.reason(), "not-genuine");
}

// ---- closing the player ----

TEST(closing_is_quick_at_any_moment) {
    const std::pair<const char*, const char*> moments[] = {{"feed=silent", "/latest"}, {"feed=slow", "/latest"}, {"manifest=silent", ".update"},
                                                           {"setup=silent", ".exe"}, {"setup=slow", ".exe"}, {"setup=endless", ".exe"}};
    for (const auto& [faults, request] : moments) {
        const Sandbox box;
        Player player(box.data());
        g_feed->publish(kNext, plainSetup(20'000'000));
        player.start(g_feed->url(faults));
        player.updater->checkNow();
        CHECK(player.waitUntil([&] { return g_feed->requestsFor(request) > 0; }));
        player.idle(150);
        const double before = log::nowMs();
        player.close();
        const double took = log::nowMs() - before;
        std::printf("  %s: closed in %.1f ms\n", faults, took);
        CHECK(took < 1000);
        CHECK(player.files().empty());
    }
}

TEST(closing_while_a_stored_setup_is_verified) {
    const Sandbox box;
    Player player(box.data());
    const std::string setup = plainSetup(150'000'000);
    fs::create_directories(player.updates());
    writeFile(player.updates() / kPair[0], manifestFor(kNext, setup));
    writeFile(player.updates() / kPair[1], setup);
    for (const DWORD moment : {0, 20, 60}) {
        player.start(g_feed->url("feed=silent"));
        player.updater->checkNow();                          // no need to wait for the first look into the folder
        Sleep(moment);
        const double before = log::nowMs();
        player.close();
        CHECK(log::nowMs() - before < 1000);
        CHECK(player.files() == kPair);                      // an interrupted look proves nothing and deletes nothing
    }
    const double before = log::nowMs();
    CHECK(storeHoldsGenuine(kNextVersion));
    std::printf("  verifying 150 MB took %.0f ms\n", log::nowMs() - before);
}

// ---- between download and start ----

TEST(setup_swapped_on_disk) {
    const std::string evil = stubSetup("evil"), genuine = stubSetup();
    const test::SigningKey stranger;
    const std::map<std::string, std::function<void(const fs::path& setup, const fs::path& manifest)>> attacks = {
        {"setup replaced", [&](auto& setup, auto&) { writeFile(setup, evil); }},
        {"setup and manifest replaced", [&](auto& setup, auto& manifest) { writeFile(setup, evil); writeFile(manifest, manifestFor(kNext, evil, stranger)); }},
        {"one byte added", [&](auto& setup, auto&) { writeFile(setup, genuine + "x"); }},
        {"cut short", [&](auto& setup, auto&) { writeFile(setup, genuine.substr(0, 1000)); }},
        {"genuine manifest of another version", [&](auto&, auto& manifest) { writeFile(manifest, manifestFor(kAfterNext, genuine)); }},
        {"genuine manifest of the running version", [&](auto&, auto& manifest) { writeFile(manifest, manifestFor(toString(appVersion()), genuine)); }},
        {"huge manifest", [&](auto&, auto& manifest) { writeFile(manifest, std::string(5'000'000, 'a')); }},
        {"manifest gone", [&](auto&, auto& manifest) { fs::remove(manifest); }},
        {"setup gone", [&](auto& setup, auto&) { fs::remove(setup); }},
        {"setup is a folder", [&](auto& setup, auto&) { fs::remove(setup); fs::create_directory(setup); }},
    };
    for (const auto& [name, attack] : attacks) {
        const Sandbox box;
        Player player(box.data());
        makeReady(player);
        attack(player.updates() / kPair[1], player.updates() / kPair[0]);
        CHECK(!player.updater->launchInstaller(true));
        CHECK_EQ(player.status().stage, Stage::Failed);
        CHECK(!player.status().message.empty());
        CHECK_EQ(player.settings.failedUpdateCount, 0);
        Sleep(100);
        CHECK(box.launches(0).empty());
        std::printf("  refused: %s\n", name.c_str());

        REQUIRE(player.checkAndWait());                      // "Check for updates" puts it right
        if (name == "setup is a folder") continue;           // that takes more than an updater
        CHECK_EQ(player.status().stage, Stage::Ready);
        CHECK(storeHoldsGenuine(kNextVersion));
    }
}

// Symbolic links need a privilege; any other reparse point on the file goes through the same check.
TEST(setup_that_is_a_link) {
    const Sandbox box;
    Player player(box.data());
    makeReady(player);
    CHECK(storeHoldsGenuine(kNextVersion));
    {
        const update::Handle file(CreateFileW((player.updates() / kPair[1]).c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        REPARSE_GUID_DATA_BUFFER link{.ReparseTag = 0x42, .ReparseDataLength = 1, .ReparseGuid = {0x8a1c4e2b, 0x1111, 0x4222, {1, 2, 3, 4, 5, 6, 7, 8}}};
        DWORD returned = 0;
        CHECK(DeviceIoControl(file.get(), FSCTL_SET_REPARSE_POINT, &link, REPARSE_GUID_DATA_BUFFER_HEADER_SIZE + 1, nullptr, 0, &returned, nullptr));
    }
    CHECK(!storeHoldsGenuine(kNextVersion));                    // although the bytes are still the genuine ones
    CHECK(!player.updater->launchInstaller(true));
    CHECK(box.launches(0).empty());
}

// Somebody waits for the verification to begin and then puts another program in the place of the setup.
TEST(setup_swapped_during_the_start) {
    const std::string genuine = stubSetup() + std::string(60'000'000, '\0');             // long enough to hash
    const Sandbox box;
    size_t started = 0, refused = 0;
    for (int round = 0; round < 24; ++round) {
        Player player(box.data());
        g_feed->publish(kNext, genuine);
        player.start(g_feed->url());
        REQUIRE(player.checkAndWait());
        CHECK_EQ(player.status().stage, Stage::Ready);
        const std::wstring setup = (player.updates() / kPair[1]).wstring(), bait = box.path("bait.exe").wstring(),
                           aside = box.path("aside.exe").wstring();
        writeFile(bait, stubSetup("evil"));
        const double strike = log::nowMs() + 2 * round;
        const std::jthread attacker([&](std::stop_token stop) {
            while (log::nowMs() < strike) YieldProcessor();
            while (!stop.stop_requested() && !MoveFileExW(setup.c_str(), aside.c_str(), MOVEFILE_REPLACE_EXISTING)) {}
            MoveFileExW(bait.c_str(), setup.c_str(), 0);
        });
        ++(player.updater->launchInstaller(false) ? started : refused);
    }
    const auto launches = box.launches(started);
    std::printf("  %zu started, %zu refused\n", started, refused);
    CHECK_EQ(launches.size(), started);
    CHECK(started > 0);
    for (const std::string& launch : launches) CHECK(launch.starts_with("genuine|"));
}

TEST(updates_folder_replaced_by_a_junction) {
    const Sandbox box;
    const fs::path target = box.path("somewhere else");
    fs::create_directories(target);
    {
        Player player(box.data());                           // before the download
        makeJunction(player.updates(), target);
        g_feed->publish(kNext, plainSetup());
        player.start(g_feed->url());
        REQUIRE(player.checkAndWait());
        CHECK_EQ(player.status().stage, Stage::Failed);
        CHECK_EQ(player.reason(), "disk");
        CHECK(fs::is_empty(target));
        CHECK_EQ(g_feed->requestsFor(".exe"), 0);
        player.close();
        RemoveDirectoryW(player.updates().c_str());
    }
    {
        Player player(box.data());                           // after it
        makeReady(player);
        fs::remove(target);
        fs::rename(player.updates(), target);
        makeJunction(player.updates(), target);
        CHECK(!player.updater->launchInstaller(false));
        CHECK(box.launches(0).empty());
        player.close();

        player.start(g_feed->url("feed=500"));               // and at the next start
        REQUIRE(player.checkAndWait());
        CHECK_EQ(player.status().stage, Stage::Failed);
        CHECK(player.files() == kPair);                      // seen through the junction, untouched
        player.close();
        RemoveDirectoryW(player.updates().c_str());
    }
}

TEST(updates_folder_is_held_while_in_use) {
    const Sandbox box;
    Player player(box.data());
    g_feed->publish(kNext, plainSetup(20'000'000));
    player.start(g_feed->url("setup=slow"));
    player.updater->checkNow();
    CHECK(player.waitUntil([&] { return player.status().progress > 0; }));
    const std::wstring updates = player.updates().wstring(), moved = box.path("moved").wstring();
    CHECK(!MoveFileW(updates.c_str(), moved.c_str()));
    CHECK(!MoveFileW(box.data().c_str(), moved.c_str()));
    CHECK(player.files() == kPart);
    const update::Handle writer(CreateFileW((player.updates() / kPart[0]).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                            nullptr, OPEN_EXISTING, 0, nullptr));
    CHECK(!writer);
    player.close();
    CHECK(player.files().empty());
}

// ---- the next start of the player ----

TEST(stored_setup_is_offered_again_after_a_restart) {
    const Sandbox box;
    Player player(box.data());
    makeReady(player);
    player.close();
    writeFile(player.updates() / setupFileName(appVersion()), "old");
    writeFile(player.updates() / (setupFileName(later(3)) + ".part"), "half");
    writeFile(player.updates() / ("AtomPlayer-" + kFarAhead + ".update"), "nonsense");
    writeFile(player.updates() / "notes.txt", "not ours");
    const size_t requests = g_feed->requests().size();
    player.start(g_feed->url());
    REQUIRE(player.waitFor({Stage::Ready}, 6000));
    CHECK_EQ(player.status().newVersion, kNext);
    CHECK(player.status().message.empty());                  // nobody asked
    CHECK_EQ(g_feed->requests().size(), requests);           // and the network was not needed
    CHECK(player.files() == (std::vector<std::string>{kPair[0], kPair[1], "notes.txt"}));
    CHECK(player.updater->launchInstaller(false));
    CHECK_EQ(box.launches(1).size(), size_t{1});
}

TEST(stored_setup_changed_meanwhile) {
    const Sandbox box;
    Player player(box.data());
    makeReady(player);
    player.close();
    writeFile(player.updates() / kPair[1], stubSetup("evil"));
    player.start(g_feed->url());
    CHECK(player.waitUntil([&] { return player.files().empty(); }, 6000));
    CHECK_EQ(player.status().stage, Stage::Idle);
    CHECK(!player.updater->launchInstaller(false));
    REQUIRE(player.checkAndWait());                          // a good one is fetched again
    CHECK_EQ(player.status().stage, Stage::Ready);
    CHECK(readFile(player.updates() / kPair[1]) == stubSetup());
}

TEST(after_a_successful_update) {
    const Sandbox box;
    Player player(box.data());
    const std::string version = toString(appVersion()), setup = plainSetup();
    fs::create_directories(player.updates());
    writeFile(player.updates() / ("AtomPlayer-Setup-" + version + ".exe"), setup);
    writeFile(player.updates() / ("AtomPlayer-" + version + ".update"), manifestFor(version, setup));
    player.settings.failedUpdate = version;
    player.settings.failedUpdateCount = 1;
    player.start(g_feed->url());
    CHECK_EQ(player.settings.failedUpdate, "");
    CHECK_EQ(player.settings.failedUpdateCount, 0);
    CHECK(player.waitUntil([&] { return player.files().empty(); }, 6000));
    CHECK_EQ(player.status().stage, Stage::Idle);
}

TEST(setup_that_failed_twice) {
    const Sandbox box;
    Player player(box.data());
    makeReady(player);
    CHECK(player.updater->launchInstaller(false));
    for (const int failures : {1, 2}) {
        CHECK_EQ(player.settings.failedUpdateCount, failures);
        player.close();
        player.start(g_feed->url());                         // still the old version
        REQUIRE(player.waitFor({Stage::Ready, Stage::Available}, 6000));
        CHECK_EQ(player.status().stage, failures == 1 ? Stage::Ready : Stage::Available);
        CHECK_EQ(player.updater->launchInstaller(false), failures == 1);
    }
    const size_t requests = g_feed->requests().size();
    player.updater->download();                              // the user wants it anyway
    REQUIRE(player.waitFor({Stage::Ready}));
    CHECK_EQ(g_feed->requests().size(), requests);
    CHECK(player.updater->launchInstaller(false));
    CHECK_EQ(player.settings.failedUpdateCount, 3);
    CHECK_EQ(box.launches(3).size(), size_t{3});

    player.close();
    player.start(g_feed->url());
    REQUIRE(player.waitFor({Stage::Available}, 6000));
    fs::remove(player.updates() / kPair[1]);                 // the click still leads somewhere
    player.updater->download();
    CHECK(player.waitFor({Stage::Ready}, 5000));
    CHECK(storeHoldsGenuine(kNextVersion));
}

TEST(newer_and_withdrawn_releases) {
    const Sandbox box;
    Player player(box.data());
    makeReady(player);
    player.close();
    g_feed->publish(kAfterNext, plainSetup());
    player.start(g_feed->url("setup=truncate"));             // the newer one cannot be had: the stored one stays
    REQUIRE(player.waitFor({Stage::Ready}, 6000));
    REQUIRE(player.checkAndWait());
    CHECK_EQ(player.status().stage, Stage::Ready);
    CHECK_EQ(player.status().newVersion, kNext);
    CHECK_EQ(player.status().message, L"Could not reach GitHub. Check your internet connection and try again.");
    CHECK(player.files() == kPair);

    player.close();
    player.start(g_feed->url());
    REQUIRE(player.waitFor({Stage::Ready}, 6000));
    REQUIRE(player.checkAndWait());
    CHECK_EQ(player.status().stage, Stage::Ready);
    CHECK_EQ(player.status().newVersion, kAfterNext);
    CHECK(player.files() == pairOf(later(2)));

    g_feed->clear();                                         // taken back by the publisher
    REQUIRE(player.checkAndWait());
    CHECK_EQ(player.status().stage, Stage::UpToDate);
    CHECK(player.files().empty());
    CHECK(!player.updater->launchInstaller(false));
}

// ---- players in processes of their own ----

std::wstring playerCommand(const std::wstring& feed, const fs::path& data, const std::string& options) {
    std::string hex;
    for (const uint8_t byte : key().publicKey) {
        char text[3];
        std::snprintf(text, sizeof text, "%02x", byte);
        hex += text;
    }
    return L"\"" + ownPath() + L"\" --player \"" + feed + L"\" \"" + data.wstring() + L"\" " + fromUtf8(hex + " " + options);
}

// Nobody touches this one; it writes down what became of it. Options: ask seconds= checked-ago= auto= failed=
int actAsPlayer(int argc, wchar_t** argv) {
    PublicKey publicKey{};
    const std::string hex = toUtf8(argv[4]);
    for (size_t i = 0; i < publicKey.size(); ++i) publicKey[i] = static_cast<uint8_t>(std::stoi(hex.substr(2 * i, 2), nullptr, 16));
    Player player(argv[3]);
    const int64_t now = std::time(nullptr);
    DWORD seconds = 30;
    bool ask = false;
    for (int i = 5; i < argc; ++i) {
        const std::string option = toUtf8(argv[i]), name = option.substr(0, option.find('=')), value = option.substr(std::min(option.size(), name.size() + 1));
        if (name == "ask") ask = true;
        else if (name == "seconds") seconds = std::stoul(value);
        else if (name == "checked-ago") player.settings.lastUpdateCheck = now - std::stoll(value);
        else if (name == "auto") player.settings.autoUpdate = value == "1";
        else if (name == "failed") { player.settings.failedUpdate = value; player.settings.failedUpdateCount = 2; }
    }
    const int64_t checkedBefore = player.settings.lastUpdateCheck;
    player.start(argv[2], {&publicKey, 1});
    if (ask) player.updater->checkNow();
    player.idle(seconds * 1000);

    const bool message = std::any_of(player.seen.begin(), player.seen.end(), [](const UpdateStatus& s) { return !s.message.empty(); });
    writeFile(fs::path(argv[3]) / "result.txt", std::string(kStageNames[static_cast<int>(player.status().stage)]) + (message ? " message" : "") +
              (player.settings.lastUpdateCheck != checkedBefore ? " checked" : "") + " files=" + std::to_string(player.files().size()) + "\n");
    return 0;
}

TEST(killed_in_the_middle) {
    const Sandbox box;
    g_feed->publish(kNext, plainSetup(8'000'000));
    Player player(box.data());
    {
        ChildProcess other(playerCommand(g_feed->url("setup=slow"), box.data(), "ask"));
        CHECK(player.waitUntil([&] { return !player.files().empty(); }));
        player.idle(300);
        CHECK(player.files() == kPart);
        other.kill();
    }
    CHECK(player.files().empty());                           // Windows has removed it

    std::mt19937 random(5);
    std::map<std::string, int> leftovers;
    for (int round = 0; round < 60; ++round) {
        std::error_code ignored;
        fs::remove_all(player.updates(), ignored);
        ChildProcess other(playerCommand(g_feed->url(), box.data(), "ask"));
        if (round % 2) {                                     // at any moment
            const double end = log::nowMs() + random() % 80;
            while (log::nowMs() < end) YieldProcessor();
        } else {                                             // as the download is being given its final name
            const std::wstring manifest = (player.updates() / kPair[0]).wstring();
            for (int i = 0; i < 2'000'000 && GetFileAttributesW(manifest.c_str()) == INVALID_FILE_ATTRIBUTES; ++i) YieldProcessor();
        }
        other.kill();
        std::string left;
        for (const std::string& file : player.files()) left += file + " ";
        ++leftovers[left.empty() ? "nothing" : left];
        CHECK(storeHoldsGenuine(kNextVersion) || !fs::exists(player.updates() / kPair[1]));     // under its final name a setup is always whole
    }
    for (const auto& [files, count] : leftovers) std::printf("  %2d x left %s\n", count, files.c_str());

    player.start(g_feed->url());
    REQUIRE(player.checkAndWait());
    CHECK_EQ(player.status().stage, Stage::Ready);
    CHECK(player.files() == kPair);
}

TEST(automatic_checks) {
    SYSTEM_POWER_STATUS power{};
    GetSystemPowerStatus(&power);
    if (power.ACLineStatus == 0) {
        std::printf("  on battery there are no automatic checks\n");
        throw test::Skip{};
    }
    struct Scenario { const char* name; std::string options; const char* faults; const char* result; int feedRequests; };
    const Scenario all[] = {
        {"first", "", "", "ready checked files=2", 1},
        {"too-early", "seconds=18", "", "idle files=0", 0},
        {"checked-today", "checked-ago=3600", "", "idle files=0", 0},
        {"checked-yesterday", "checked-ago=90000", "", "ready checked files=2", 1},
        {"clock-set-back", "checked-ago=-9000000", "", "ready checked files=2", 1},
        {"updates-off", "auto=0", "", "available checked files=0", 1},
        {"failed-twice", "failed=" + kNext, "", "available checked files=0", 1},
        {"another-failed-twice", "failed=" + toString(later(5)), "", "ready checked files=2", 1},
        {"server-trouble", "", "&feed=500", "idle checked files=0", 1},
        {"forged", "", "&manifest=garbage", "idle checked files=0", 1},
        {"broken-download", "", "&setup=truncate", "idle checked files=0", 1},
        {"no-network", "", nullptr, "idle files=0", 0},
    };
    const Sandbox box;
    g_feed->publish(kNext, plainSetup());
    std::vector<std::unique_ptr<ChildProcess>> players;
    for (const Scenario& scenario : all) {
        const std::wstring feed = scenario.faults ? g_feed->url("run=" + std::string(scenario.name) + "." + scenario.faults) : L"http://127.0.0.1:9/latest";
        players.push_back(std::make_unique<ChildProcess>(playerCommand(feed, box.path(scenario.name), scenario.options)));
    }
    for (size_t i = 0; i < std::size(all); ++i) {
        const Scenario& scenario = all[i];
        CHECK(players[i]->finished(45'000));
        const std::string result = readFile(box.path(scenario.name) / "result.txt");
        std::printf("  %s: %s", scenario.name, result.c_str());
        CHECK_EQ(result, std::string(scenario.result) + "\n");
        CHECK_EQ(g_feed->requestsFor("run=" + std::string(scenario.name) + "."), scenario.feedRequests);
    }
}

// Do the built-in keys vouch for this release, as installed players will ask? publish.ps1 does not release it otherwise.
int checkRelease(const fs::path& folder) {
    const std::string setup = readFile(folder / setupFileName(appVersion()));
    const auto manifest = verifyManifest(readFile(folder / manifestFileName(appVersion())), kUpdateKeys);
    const bool good = manifest && manifest->version == appVersion() && manifest->size == setup.size() && manifest->sha256 == hashOf(setup);
    std::printf("%s: players %s this release\n", setupFileName(appVersion()).c_str(), good ? "accept" : "REFUSE");
    return good ? 0 : 1;
}

int wmain(int argc, wchar_t** argv) {
    const std::wstring_view first = argc > 1 ? argv[1] : L"";
    if (first == L"--check-release" && argc == 3) return checkRelease(argv[2]);
    if (first == L"/S") return actAsSetup();
    if (first == L"--player" && argc >= 5) return actAsPlayer(argc, argv);
    Feed feed;
    if (!feed.runs()) {
        std::printf("Nothing was tested: these tests need Python for tests/feed_server.py\n");
        return 77;
    }
    g_feed = &feed;
    std::string filter = toUtf8(first);
    char* arguments[] = {nullptr, filter.data()};
    return test::run(argc > 1 ? 2 : 1, arguments);
}
