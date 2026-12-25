#include "app/toolbar.h"

#include <algorithm>

namespace atom {
namespace {

using namespace ui;

constexpr float kLeft = 11, kTop = 9, kHeight = 28, kGap = 6, kSearch = 150, kSearchLeast = 60, kSearchBesideUpdate = 100;

RECT onScreen(const Widget& w) { return w.window()->toScreen(w.bounds()); }

}  // namespace

Toolbar::Toolbar(App& app, CommandHost& host) : app_(app), host_(host) {
    open_ = emplace<PushButton>(L"Open");
    open_->isDefault = true;
    open_->icon = Icon::Plus;
    open_->setTooltip(L"Open files (Ctrl+O)");
    open_->onClick = [this] { runCommand(Cmd::OpenFiles, app_, host_); };
    folder_ = emplace<IconButton>(Icon::Folder);
    folder_->setTooltip(L"Open a folder (Ctrl+Shift+O)");
    folder_->onClick = [this] { runCommand(Cmd::OpenFolder, app_, host_); };
    subtitles_ = emplace<IconButton>(Icon::Subtitles);
    subtitles_->setTooltip(L"Subtitles (V)");
    subtitles_->setEnabled(false);
    subtitles_->onClick = [this] { openSubtitles(); };
    menu_ = emplace<IconButton>(Icon::Menu);
    menu_->onClick = [this] { if (onMenu) onMenu(onScreen(*menu_)); };
    update_ = emplace<PushButton>(L"");
    update_->icon = Icon::Download;
    update_->setVisible(false);
    update_->onClick = [this] { runCommand(Cmd::InstallUpdate, app_, host_); };
    search_ = emplace<SearchField>();
    captions_ = emplace<CaptionButtons>();
    setUpdate({}, {});
}

void Toolbar::refresh(uint32_t changes) {
    if (changes & (kPlayback | kCurrent)) subtitles_->setEnabled(!app_.stopped() && app_.player().hasVideo);
}

void Toolbar::openSubtitles() {
    if (const int id = host_.popUp(onScreen(*subtitles_), subtitleMenu(app_))) runCommand(static_cast<Cmd>(id), app_, host_);
}

void Toolbar::setUpdate(std::wstring text, std::wstring tooltip) {
    menu_->setTooltip(text.empty() ? L"Menu (Alt)" : L"Menu (Alt). " + text + L": see Help");
    update_->setTooltip(std::move(tooltip));
    if (update_->text != text) update_->setText(std::move(text));
    layout();
}

void Toolbar::setCaptions(Rect place) {
    captions_->setBounds(place);
    layout();
}

void Toolbar::layout() {
    const float y = bounds_.y + kTop;
    open_->setBounds({bounds_.x + kLeft, y, open_->preferredWidth(), kHeight});
    float x = open_->bounds().right() + kGap;
    for (IconButton* button : {folder_, subtitles_, menu_}) {
        button->setBounds({x, y, kHeight, kHeight});
        x += kHeight;
    }
    const float right = captions_->bounds().x - kGap, room = right - x - kGap, update = update_->preferredWidth() + kGap;
    const bool wanted = !update_->text.empty(), shown = wanted && room >= update + kSearchBesideUpdate;
    const float search = std::clamp(room - (shown ? update : 0), kSearchLeast, kSearch);
    search_->setBounds({right - search, y, search, kHeight});
    update_->setVisible(shown);
    if (shown) update_->setBounds({search_->bounds().x - update, y, update - kGap, kHeight});
    if (updateOnMenu_ == (wanted && !shown)) return;
    updateOnMenu_ = !updateOnMenu_;
    menu_->invalidate();
}

void Toolbar::paintOver(Painter& p) {
    if (!updateOnMenu_) return;
    const Rect menu = menu_->bounds();
    const Point at{menu.right() - 7, menu.y + 8};
    p.circle(at, 5.5f, theme::sheetTop);
    p.circle(at, 4, theme::accentBar);
}

bool Toolbar::hitTest(Point p) const { return bounds_.contains(p) || captions_->bounds().contains(p); }

bool Toolbar::isEmpty(Point p) const {
    for (const Widget* control : std::initializer_list<const Widget*>{open_, folder_, subtitles_, menu_, update_, search_, captions_})
        if (control->visible() && control->hitTest(p)) return false;
    return true;
}

void Toolbar::places(const PlaceSink& sink) const {
    using Caption = CaptionButtons::Button;
    sink("open", open_->bounds());
    sink("folder", folder_->bounds());
    sink("subtitles", subtitles_->bounds());
    sink("menu", menu_->bounds());
    if (update_->visible()) sink("update", update_->bounds());
    sink("search", search_->bounds());
    sink("minimize", captions_->buttonBounds(Caption::Minimize));
    sink("maximize", captions_->buttonBounds(Caption::Maximize));
    sink("close", captions_->buttonBounds(Caption::Close));
}

}  // namespace atom
