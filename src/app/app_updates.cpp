// What becomes of a new version: told, downloaded, installed.
#include <windows.h>

#include <filesystem>
#include <utility>

#include "app/app_impl.h"

namespace atom {
namespace {

using Stage = UpdateStatus::Stage;

// The setup writes down where it installs. An update replaces that copy and no other.
bool isInstalledCopy() {
    wchar_t installed[1024], own[1024];
    DWORD bytes = sizeof installed;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\AtomPlayer", L"InstallFolder", RRF_RT_REG_SZ, nullptr, installed, &bytes) != ERROR_SUCCESS) return false;
    const DWORD length = GetModuleFileNameW(nullptr, own, ARRAYSIZE(own));
    std::error_code error;
    return length < ARRAYSIZE(own) && std::filesystem::equivalent(installed, std::filesystem::path(own).parent_path(), error);
}

}  // namespace

void App::Impl::startUpdater(HWND hwnd, UINT message, const std::wstring& testFeed, std::span<const PublicKey> testKeys) {
    installed = isInstalledCopy();
    if (!installed) updater.onlyTell();
    updater.start(hwnd, message, &settings, [this] { updateChanged(); }, testFeed, testKeys);
}

void App::Impl::updateChanged() {
    keepSettings();                             // the time of the last check
    const std::wstring before = std::exchange(updateMessage, updater.status().message);
    notify(kUpdates);
    if (!updateMessage.empty() && updateMessage != before) announce(updateMessage);
}

// At the end of the program. Windows itself going down is no time for it.
void App::Impl::installWaitingUpdate() {
    const bool wanted = settings.autoUpdate || updateWanted;
    if (wanted && !setupRuns && updater.status().stage == Stage::Ready && !GetSystemMetrics(SM_SHUTTINGDOWN)) updater.launchInstaller(false);
}

void App::setAutoUpdate(bool on) {
    Impl& d = *impl_;
    d.settings.autoUpdate = on;
    if (!on) d.updateWanted = false;
    d.keepSettings();
    if (on && d.updater.status().stage == Stage::Available) d.updater.download();
    d.notify(kUpdates);
}

bool App::installUpdate() {
    Impl& d = *impl_;
    const Stage stage = d.updater.status().stage;
    if (stage != Stage::Available && stage != Stage::Ready) return false;
    if (!d.installed) {
        d.announce(L"This copy of Atom Player is not installed, so it cannot update itself. New versions are at github.com/Dark4pooria/Atom-player/releases.");
        return false;
    }
    d.updateWanted = true;
    if (stage == Stage::Available) {
        d.updater.download();
        return false;
    }
    d.setupRuns = d.setupRuns || d.updater.launchInstaller(true);
    if (d.setupRuns) return true;
    d.notify(kUpdates);
    const UpdateStatus& status = d.updater.status();
    d.announce(status.stage == Stage::Failed ? status.message : L"The update could not be started. Please try again later.");
    return false;
}

}  // namespace atom
