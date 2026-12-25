#include "setup/remove_window.h"
#include <cmath>

namespace atom::setup {

using namespace ui;

void RemoveWindow::addOptions() {
    settings_ = root().emplace<Checkbox>(L"Also delete my settings");
    addStop(settings_, [this] { settings_->setChecked(!settings_->checked()); });
}

void RemoveWindow::placeOptions(Rect area) {
    const float w = checkboxWidth(*settings_);
    settings_->setBounds({std::round(area.x + (area.w - w) / 2), area.y, w, area.h});
}

void RemoveWindow::places(const PlaceSink& tell) const {
    SetupWindow::places(tell);
    if (settings_->visible()) tell("settings", settings_->bounds());
}

std::vector<Words> RemoveWindow::texts() const {
    std::vector<Words> all = SetupWindow::texts();
    if (settings_->visible()) all.push_back(checkboxWords(*settings_));
    return all;
}

void RemoveWindow::showOptions(bool visible) { settings_->setVisible(visible); }

void RemoveWindow::begin() {
    show(Page::Options, L"Remove Atom Player?", L"Your videos and music stay where they are.",
         {L"Remove", [this] { startRemoving(); }}, {L"Cancel", [this] { close(); }});
}

void RemoveWindow::startRemoving() {
    work(L"Removing Atom Player", [folder = folder_, removeSettings = settings_->checked()](const Progress& progress, std::wstring& error) {
        return uninstall(folder, removeSettings, progress, error);
    });
}

void RemoveWindow::onSucceeded(const std::wstring&) {
    show(Page::Result, L"Atom Player was removed.", settings_->checked() ? L"Your settings were deleted too." : L"Your settings were kept.",
         {L"Close", [this] { close(); }});
}

void RemoveWindow::onFailed(const std::wstring& reason) {
    show(Page::Options, L"Atom Player could not be removed.", withShortPath(reason, folder_), {L"Try again", [this] { startRemoving(); }}, {L"Close", [this] { close(); }});
}

}  // namespace atom::setup
