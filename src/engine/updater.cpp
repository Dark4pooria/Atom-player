#include "engine/updater.h"

#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "core/format.h"
#include "core/json.h"
#include "core/log.h"
#include "core/update_keys.h"
#include "engine/http_get.h"
#include "engine/update_store.h"

namespace atom {

namespace {

using update::Fetch;
using update::Handle;
using update::Store;
using Stage = UpdateStatus::Stage;

constexpr const char* kLatestRelease = "https://api.github.com/repos/Dark4pooria/Atom-player/releases/latest";
constexpr int64_t kHour = 3600, kDay = 24 * kHour;           // seconds
constexpr int64_t kFirstCheckDelay = 20;                     // start-up and the first video come first
constexpr DWORD kStoredSetupDelayMs = 3000;
constexpr uint64_t kMaxJsonBytes = 1 << 20;
constexpr DWORD kSmallFileSeconds = 60, kSetupSeconds = 2 * 3600;
constexpr int kMaxFailures = 2;

enum class Outcome { Done, Cancelled, Offline, BadAnswer, NotGenuine, Damaged, DiskError };

const char* logName(Outcome outcome) {
    switch (outcome) {
        case Outcome::Offline: return "offline";
        case Outcome::BadAnswer: return "bad-answer";
        case Outcome::NotGenuine: return "not-genuine";
        case Outcome::Damaged: return "damaged";
        case Outcome::DiskError: return "disk";
        default: return "none";
    }
}

std::wstring sentence(Outcome outcome) {
    switch (outcome) {
        case Outcome::Offline: return L"Could not reach GitHub. Check your internet connection and try again.";
        case Outcome::BadAnswer: return L"GitHub did not give a usable answer. Please try again later.";
        case Outcome::NotGenuine: return L"The update offered on GitHub is not genuine, so it was refused.";
        case Outcome::Damaged: return L"The downloaded update was damaged, so it was not installed. Please try again later.";
        case Outcome::DiskError: return L"The update could not be saved. Check that there is enough free disk space and try again.";
        default: return {};
    }
}

Outcome outcomeOf(Fetch result) {
    switch (result) {
        case Fetch::Done: return Outcome::Done;
        case Fetch::Cancelled: return Outcome::Cancelled;
        case Fetch::Unreachable: return Outcome::Offline;
        default: return Outcome::BadAnswer;
    }
}

int64_t unixNow() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

bool onBattery() {
    SYSTEM_POWER_STATUS power{};
    return GetSystemPowerStatus(&power) && power.ACLineStatus == 0;
}

// Windows 10 2004 and newer can tell; older versions count as not metered.
bool onMeteredConnection() {
    const HMODULE library = LoadLibraryExW(L"iphlpapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return false;
    NL_NETWORK_CONNECTIVITY_HINT hint{};
    const auto getHint = reinterpret_cast<decltype(&GetNetworkConnectivityHint)>(GetProcAddress(library, "GetNetworkConnectivityHint"));
    const bool known = getHint && getHint(&hint) == NO_ERROR;
    FreeLibrary(library);
    return known && (hint.ConnectivityCost == NetworkConnectivityCostHintFixed || hint.ConnectivityCost == NetworkConnectivityCostHintVariable);
}

// Only numbers made by this program and fixed words end up on the command line.
bool startSetup(const update::GenuineSetup& setup, bool relaunch) {
    wchar_t systemFolder[MAX_PATH];
    const UINT length = GetSystemDirectoryW(systemFolder, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return false;
    std::wstring command = L"\"" + setup.path + L"\" /S /UPDATE" + (relaunch ? L" /RELAUNCH" : L"");
    STARTUPINFOW startup{.cb = sizeof startup};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(setup.path.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_DEFAULT_ERROR_MODE, nullptr, systemFolder, &startup, &process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

}  // namespace

struct Updater::Impl {
    struct Wishes { bool check = false, download = false, asked = false; };      // asked: by the user, not by itself
    struct Report { UpdateStatus status; bool asked = false; };
    struct Offer { UpdateManifest manifest; std::string manifestText, setupUrl; };

    ~Impl() {
        SetEvent(cancel.get());
        if (worker.joinable()) worker.join();
    }

    // ---- UI thread ----
    void wish(Wishes wanted);
    void apply(Report report);
    bool failedTooOften(const std::string& version) const {
        return settings->failedUpdate == version && settings->failedUpdateCount >= kMaxFailures;
    }

    HWND notifyWindow = nullptr;
    UINT notifyMessage = 0;
    Settings* settings = nullptr;
    std::function<void()> onChange;
    UpdateStatus status;
    std::thread worker;

    // ---- fixed before the worker starts ----
    std::vector<PublicKey> keys;
    std::string feed;
    bool loopback = false, tellsOnly = false;
    int64_t firstCheck = 0;
    Handle cancel{CreateEventW(nullptr, TRUE, FALSE, nullptr)}, wake{CreateEventW(nullptr, FALSE, FALSE, nullptr)};

    // ---- shared ----
    std::mutex mutex;
    Wishes wishes;
    std::optional<Report> reported;
    std::atomic<int64_t> checkedAt{0};

    // ---- worker ----
    void run();
    std::optional<Wishes> waitForWork(int64_t nextCheck);
    void findStored();
    int64_t check(bool asked);                  // returns when to look again without being asked
    Outcome findOffer();
    void download(bool asked);
    Outcome fetchSetup(bool asked);
    bool isStored();                            // the offered setup, or an earlier one while nothing is offered
    void report(UpdateStatus news, bool asked);
    void reportReady(bool asked);
    void reportFailure(Outcome outcome, bool asked);

    std::optional<Offer> offer;                 // newer than this version, manifest verified
    std::optional<Version> stored;              // setup on disk that was genuine when last looked at
};

// ---- worker ----

void Updater::Impl::run() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    const HANDLE events[] = {cancel.get(), wake.get()};
    if (WaitForMultipleObjects(2, events, FALSE, kStoredSetupDelayMs) == WAIT_OBJECT_0) return;
    if (!tellsOnly) findStored();
    int64_t nextCheck = firstCheck;
    while (const auto work = waitForWork(nextCheck)) {
        if (work->check) nextCheck = check(work->asked);
        if (work->download) download(work->asked);
    }
}

// nullopt: the player closes.
std::optional<Updater::Impl::Wishes> Updater::Impl::waitForWork(int64_t nextCheck) {
    const HANDLE events[] = {cancel.get(), wake.get()};
    for (;;) {
        {
            const std::lock_guard lock(mutex);
            if (wishes.check || wishes.download) return std::exchange(wishes, {});
        }
        const int64_t seconds = std::clamp<int64_t>(nextCheck - unixNow(), 0, kDay);
        switch (WaitForMultipleObjects(2, events, FALSE, static_cast<DWORD>(seconds * 1000))) {
            case WAIT_OBJECT_0 + 1: break;
            case WAIT_TIMEOUT: return Wishes{.check = true};
            default: return std::nullopt;
        }
    }
}

// A setup from an earlier run is worth nothing until it has been verified again.
void Updater::Impl::findStored() {
    const auto store = Store::open();
    if (!store) return;
    for (const Version version : store->versions()) {
        if (store->openGenuine(version, keys, cancel.get())) {
            stored = version;
            break;
        }
    }
    if (WaitForSingleObject(cancel.get(), 0) == WAIT_OBJECT_0) return;           // stopped half-way: that proves nothing
    store->removeAllBut(stored);
    if (stored) reportReady(false);
}

// Reads the file again each time: it may have been changed or removed since.
bool Updater::Impl::isStored() {
    if (!stored) return false;
    const auto store = Store::open();
    const auto setup = store ? store->openGenuine(*stored, keys, cancel.get()) : std::nullopt;
    if (!setup) stored.reset();
    return setup && (!offer || setup->manifestText == offer->manifestText);
}

int64_t Updater::Impl::check(bool asked) {
    if (!asked && (onBattery() || onMeteredConnection())) return unixNow() + kHour;
    if (asked) report({.stage = Stage::Checking}, true);
    const Outcome outcome = findOffer();
    const bool answered = outcome != Outcome::Offline && outcome != Outcome::Cancelled;
    if (answered) checkedAt = unixNow();

    if (outcome != Outcome::Done) {
        reportFailure(outcome, asked);
    } else if (!offer) {
        stored.reset();                         // a release that was taken back is not installed any more
        if (const auto store = Store::open()) store->removeAllBut(std::nullopt);
        report({.stage = Stage::UpToDate, .message = L"Atom Player " + fromUtf8(toString(appVersion())) + L" is up to date."}, asked);
    } else if (isStored()) {
        reportReady(asked);
    } else {
        const std::string version = toString(offer->manifest.version);
        report({.stage = Stage::Available, .newVersion = version, .message = L"Atom Player " + fromUtf8(version) + L" is available."}, asked);
    }
    return unixNow() + (answered ? kDay : kHour);
}

// Done without an offer: there is nothing newer.
Outcome Updater::Impl::findOffer() {
    offer.reset();
    const update::HttpClient client(cancel.get(), loopback);
    std::string json, manifestText;
    const Fetch feedResult = client.get(feed, kMaxJsonBytes, kSmallFileSeconds, json);
    if (feedResult == Fetch::NotFound) return Outcome::Done;                     // no release yet
    if (feedResult != Fetch::Done) return outcomeOf(feedResult);
    const auto release = pickRelease(json, appVersion(), loopback);
    if (!release) {
        const auto parsed = json::parse(json);
        return parsed && !parsed->text("tag_name").empty() ? Outcome::Done : Outcome::BadAnswer;
    }

    const Fetch manifestResult = client.get(release->manifestUrl, kMaxManifestBytes, kSmallFileSeconds, manifestText);
    if (manifestResult != Fetch::Done) return outcomeOf(manifestResult);
    auto manifest = verifyManifest(manifestText, keys);
    if (!manifest || manifest->version != release->version || manifest->file != release->setupName || manifest->size != release->setupSize)
        return Outcome::NotGenuine;
    offer = Offer{std::move(*manifest), std::move(manifestText), release->setupUrl};
    return Outcome::Done;
}

void Updater::Impl::download(bool asked) {
    if (isStored()) return reportReady(asked);
    if (!offer) {
        check(asked);                           // reports what it finds
        if (!offer || isStored()) return;
    }
    const Outcome outcome = fetchSetup(asked);
    {
        const std::lock_guard lock(mutex);
        wishes.download = false;                // clicks during the download have been served
    }
    if (outcome == Outcome::Done) reportReady(asked);
    else reportFailure(outcome, asked);
}

Outcome Updater::Impl::fetchSetup(bool asked) {
    const UpdateManifest& manifest = offer->manifest;
    const auto store = Store::open();
    if (!store) return Outcome::DiskError;
    update::PartFile part(*store, manifest);
    if (!part) return Outcome::DiskError;

    UpdateStatus progress{.stage = Stage::Downloading, .newVersion = toString(manifest.version)};
    report(progress, asked);
    uint64_t received = 0;
    const auto save = [&](const uint8_t* data, size_t bytes) {
        received += bytes;
        const double fraction = static_cast<double>(received) / static_cast<double>(manifest.size);
        if (fraction >= progress.progress + 0.01) {
            progress.progress = fraction;
            report(progress, asked);
        }
        return part.add(data, bytes);
    };
    const update::HttpClient client(cancel.get(), loopback);
    const Fetch result = client.get(offer->setupUrl, manifest.size, kSetupSeconds, save);
    if (result == Fetch::Rejected) return Outcome::DiskError;
    if (result == Fetch::TooLarge) return Outcome::Damaged;
    if (result != Fetch::Done) return outcomeOf(result);
    if (!part.isGenuine()) return Outcome::Damaged;
    if (!part.keep(offer->manifestText)) return Outcome::DiskError;
    stored = manifest.version;
    store->removeAllBut(manifest.version);
    return Outcome::Done;
}

void Updater::Impl::reportReady(bool asked) {
    const std::string version = toString(*stored);
    report({.stage = Stage::Ready, .newVersion = version, .progress = 1, .message = L"Atom Player " + fromUtf8(version) + L" is ready to install."}, asked);
}

// Failures of automatic checks are nobody's business but the log's.
void Updater::Impl::reportFailure(Outcome outcome, bool asked) {
    if (outcome == Outcome::Cancelled) return;
    log::write("update", std::string("error=") + logName(outcome));
    UpdateStatus news;
    if (stored) news = {.stage = Stage::Ready, .newVersion = toString(*stored), .progress = 1};   // an older update is still good
    else if (asked) news = {.stage = Stage::Failed, .newVersion = offer ? toString(offer->manifest.version) : ""};
    news.message = sentence(outcome);
    report(std::move(news), asked);
}

void Updater::Impl::report(UpdateStatus news, bool asked) {
    if (!asked) news.message.clear();
    const std::lock_guard lock(mutex);
    const bool noticeOnItsWay = reported.has_value();
    reported = Report{std::move(news), asked};
    if (!noticeOnItsWay) PostMessageW(notifyWindow, notifyMessage, 0, 0);
}

// ---- UI thread ----

void Updater::Impl::wish(Wishes wanted) {
    {
        const std::lock_guard lock(mutex);
        wishes.check |= wanted.check;
        wishes.download |= wanted.download;
        wishes.asked |= wanted.asked;
    }
    SetEvent(wake.get());
}

void Updater::Impl::apply(Report report) {
    UpdateStatus& news = report.status;
    const bool mayTry = !tellsOnly && (report.asked || !failedTooOften(news.newVersion));
    if (news.stage == Stage::Ready && !mayTry) {
        news = {.stage = Stage::Available, .newVersion = news.newVersion};
    } else if (news.stage == Stage::Available && settings->autoUpdate && mayTry) {
        news = {.stage = Stage::Downloading, .newVersion = news.newVersion};
        wish({.download = true, .asked = report.asked});
    }
    if (news.stage != status.stage) {
        constexpr const char* kNames[] = {"idle", "checking", "up-to-date", "available", "downloading", "ready", "failed"};
        log::write("update", std::string("stage=") + kNames[static_cast<int>(news.stage)] + (news.newVersion.empty() ? "" : " version=" + news.newVersion));
    }
    status = std::move(news);
    if (onChange) onChange();
}

Updater::Updater() : impl_(std::make_unique<Impl>()) {}
Updater::~Updater() = default;

void Updater::onlyTell() { impl_->tellsOnly = true; }

void Updater::start(HWND notifyWnd, UINT notifyMsg, Settings* settings, std::function<void()> onChange, const std::wstring& testFeed,
                    std::span<const PublicKey> keys) {
    Impl& m = *impl_;
    m.notifyWindow = notifyWnd;
    m.notifyMessage = notifyMsg;
    m.settings = settings;
    m.onChange = std::move(onChange);
    if (const auto failed = parseVersion(settings->failedUpdate); !failed || *failed <= appVersion()) {
        settings->failedUpdate.clear();         // it did work, or another one did
        settings->failedUpdateCount = 0;
    }

    m.keys = keys.empty() ? std::vector(std::begin(kUpdateKeys), std::end(kUpdateKeys)) : std::vector(keys.begin(), keys.end());
    m.loopback = !testFeed.empty();
    m.feed = m.loopback ? toUtf8(testFeed) : kLatestRelease;
    const bool addressFits = allowedUrl(m.feed, m.loopback) && m.feed.starts_with("http:") == m.loopback;
    if (!addressFits || !m.cancel || !m.wake) return;

    const int64_t now = unixNow(), last = settings->lastUpdateCheck;
    m.firstCheck = std::max(now + kFirstCheckDelay, last <= now ? last + kDay : 0);
    m.worker = std::thread([&m] { m.run(); });
}

void Updater::pump() {
    Impl& m = *impl_;
    std::optional<Impl::Report> report;
    {
        const std::lock_guard lock(m.mutex);
        report = std::exchange(m.reported, std::nullopt);
    }
    if (const int64_t time = m.checkedAt.exchange(0)) m.settings->lastUpdateCheck = time;
    if (report) m.apply(std::move(*report));
}

const UpdateStatus& Updater::status() const { return impl_->status; }
void Updater::checkNow() { impl_->wish({.check = true, .asked = true}); }
void Updater::download() { if (!impl_->tellsOnly) impl_->wish({.download = true, .asked = true}); }

bool Updater::launchInstaller(bool relaunch) {
    Impl& m = *impl_;
    if (m.status.stage != Stage::Ready) return false;
    const auto version = parseVersion(m.status.newVersion);
    const auto store = Store::open();
    const auto setup = version && store ? store->openGenuine(*version, m.keys, m.cancel.get()) : std::nullopt;
    if (!setup) {
        m.status = {.stage = Stage::Failed, .newVersion = m.status.newVersion, .message = sentence(Outcome::Damaged)};
        log::write("update", std::string("error=") + logName(Outcome::Damaged));
        return false;
    }
    // Counted before it runs: if it fails, the old version starts again and sees the count.
    Settings& settings = *m.settings;
    if (settings.failedUpdate != m.status.newVersion) settings.failedUpdateCount = 0;
    settings.failedUpdate = m.status.newVersion;
    ++settings.failedUpdateCount;
    saveSettings(settingsFile(), settings);
    const bool started = startSetup(*setup, relaunch);
    log::write("update", started ? "setup=started" : "setup=not-started");
    return started;
}

}  // namespace atom
