#include "setup/install_window.h"
#include <shobjidl.h>
#include <cmath>
#include <optional>
#include "core/format.h"
#include "setup/files.h"

namespace atom::setup {

using namespace ui;
using Microsoft::WRL::ComPtr;

namespace {

std::wstring name(Version version) { return L"Version " + fromUtf8(toString(version)); }

std::optional<std::wstring> pickFolder(HWND owner, std::wstring start) {
    while (!folderExists(start) && !parentFolder(start).empty()) start = parentFolder(start);
    ComPtr<IFileOpenDialog> dialog;
    ComPtr<IShellItem> item;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return std::nullopt;
    dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
    dialog->SetTitle(L"Choose a folder for Atom Player");
    if (SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_PPV_ARGS(&item)))) dialog->SetFolder(item.Get());
    PWSTR path = nullptr;
    if (FAILED(dialog->Show(owner)) || FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return std::nullopt;
    std::wstring chosen = path;
    CoTaskMemFree(path);
    return chosen;
}

float checkboxWidth(const Checkbox& box) { return std::ceil(measureText(box.text, TextStyle::Body)) + 24; }

}  // namespace

InstallWindow::InstallWindow(const CommandLine& line, std::span<const uint8_t> payload)
    : SetupWindow(L"Atom Player setup", {560, 400}), commandLine_(line), payload_(payload), neededBytes_(requiredBytes(payload)),
      existing_(findExisting()), options_(defaultOptions()) {
    if (!line.folder.empty()) options_.folder = line.folder;
}

// ---- options ---------------------------------------------------------------------------------------------------

void InstallWindow::addOptions() {
    folder_ = root().emplace<FolderField>();
    change_ = root().emplace<PushButton>(L"Change\u2026");
    change_->onClick = [this] { changeFolder(); };
    addStop(change_, change_->onClick);
    note_ = root().emplace<Note>();
    const auto addChoice = [this](const wchar_t* text, bool& choice) {
        auto* box = root().emplace<Checkbox>(text, choice);
        box->onChange = [&choice](bool on) { choice = on; };
        addStop(box, [box, &choice] { box->setChecked(choice = !choice); });
        return box;
    };
    desktop_ = addChoice(L"Desktop shortcut", options_.desktopShortcut);
    startMenu_ = addChoice(L"Start menu shortcut", options_.startMenuShortcut);
    openWith_ = addChoice(L"Show in Open with", options_.openWith);
}

void InstallWindow::placeOptions(Rect area) {
    constexpr float kGap = 10, kChoiceGap = 28;
    const float button = change_->preferredWidth();
    folder_->setBounds({area.x, area.y, area.w - button - kGap, 24});
    change_->setBounds({area.right() - button, area.y, button, 24});
    note_->setBounds({area.x + 1, area.y + 28, area.w, 18});
    float x = area.x + (area.w - checkboxWidth(*desktop_) - checkboxWidth(*startMenu_) - checkboxWidth(*openWith_) - 2 * kChoiceGap) / 2;
    for (Checkbox* box : {desktop_, startMenu_, openWith_}) {
        const float w = checkboxWidth(*box);
        box->setBounds({std::round(x), area.y + 58, w, 22});
        x += w + kChoiceGap;
    }
}

void InstallWindow::showOptions(bool visible) {
    for (Widget* widget : std::initializer_list<Widget*>{folder_, change_, note_, desktop_, startMenu_, openWith_}) widget->setVisible(visible);
}

void InstallWindow::setFolder(const std::wstring& chosen) {
    const std::wstring folder = installFolderFor(chosen);
    if (folder.empty()) return note_->set(L"Atom Player cannot be installed in " + shortPath(chosen, 230) + L".", true);
    options_.folder = folder;
    describeFolder();
    enablePrimary(true);
}

void InstallWindow::describeFolder() {
    folder_->setPath(options_.folder);
    const std::wstring needed = L"Needs " + std::to_wstring((neededBytes_ >> 20) + 1) + L" MB.";
    const bool open = !driveHasPermissions(options_.folder);
    note_->set(open ? needed + L" Programs on this drive can be changed by every account on this PC." : needed, open);
}

void InstallWindow::changeFolder() {
    if (const auto chosen = pickFolder(hwnd(), options_.folder)) setFolder(*chosen);
}

// ---- pages -----------------------------------------------------------------------------------------------------

void InstallWindow::begin() {
    if (!neededBytes_) return show(Page::Result, L"Atom Player", L"This setup is damaged. Download it again.", {L"Close", [this] { close(); }});
    if (existing_.found && existing_.version > appVersion())
        return show(Page::Result, L"A newer version is installed.",
                    name(existing_.version) + L" of Atom Player is already installed. This setup has the older version " + fromUtf8(toString(appVersion())) +
                        L".\nTo use the older one, remove Atom Player first.",
                    {L"Close", [this] { close(); }});
    commandLine_.update ? startInstalling(true) : askFirst();
}

void InstallWindow::ask(std::wstring headline, std::wstring message, std::wstring button, Action secondary) {
    const std::wstring folder = options_.folder;
    show(Page::Options, std::move(headline), std::move(message), {std::move(button), [this] { startInstalling(false); }}, std::move(secondary));
    folder_->setPath(folder);
    enablePrimary(false);                                  // until the folder has been found good
    setFolder(folder);
}

void InstallWindow::askFirst() {
    if (!existing_.found) return ask(L"Atom Player", L"Plays nearly every video and music file.\n" + name(appVersion()), L"Install");
    const std::wstring installed = name(existing_.version) + L" is installed.";
    if (isUpdate()) return ask(L"Atom Player", installed + L" This setup updates it to version " + fromUtf8(toString(appVersion())) + L".", L"Update");
    ask(L"Atom Player", installed + L" You can install it again to repair it or to change these settings.", L"Reinstall");
}

void InstallWindow::startInstalling(bool update) {
    options_.update = update;
    work(isUpdate() ? L"Updating Atom Player" : L"Installing Atom Player",
         [options = options_, payload = payload_](const Progress& progress, std::wstring& error) { return install(options, payload, progress, error); });
}

void InstallWindow::onSucceeded(const std::wstring& remark) {
    if (commandLine_.relaunch) return openPlayer();
    const std::wstring where = options_.startMenuShortcut ? L"You will find it in the Start menu." :
                               options_.desktopShortcut ? L"You will find it on the desktop." : withShortPath(L"It is in " + options_.folder + L".", options_.folder);
    show(Page::Result, L"Atom Player is ready.", remark.empty() ? where : remark, {L"Open Atom Player", [this] { openPlayer(); }}, {L"Close", [this] { close(); }});
}

void InstallWindow::openPlayer() {
    if (launch(findExisting().folder)) return close();
    show(Page::Result, L"Atom Player did not start.", L"Windows could not open it. Run this setup again to repair it.", {L"Close", [this] { close(); }});
}

void InstallWindow::onFailed(const std::wstring& reason) {
    ask(isUpdate() ? L"Atom Player could not be updated." : L"Atom Player could not be installed.",
        withShortPath(reason, options_.folder) + L"\nNothing was changed. Try again, or choose another folder.", L"Try again", {L"Close", [this] { close(); }});
}

void InstallWindow::onCancelled() { askFirst(); }

}  // namespace atom::setup
