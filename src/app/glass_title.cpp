#include "app/glass_title.h"

#include <algorithm>
#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr float kPadding = 7, kGap = 9, kTile = 26, kButton = 28, kEdge = 6;        // edge: between the buttons and the end of the glass
constexpr float kUpdatePadding = 8, kLeastName = 160;                               // with less room for the name the update goes

}  // namespace

// Words that can be clicked.
class GlassTitle::WordButton : public Button {
public:
    WordButton() : Button(false) {}
    void setText(std::wstring text) {
        text_ = std::move(text);
        repaint();
    }
    float preferredWidth() const { return std::ceil(measureText(text_, TextStyle::BodyStrong)) + 2 * kUpdatePadding; }
protected:
    void paintButton(Painter& p, bool hovered, bool down) override {
        if (hovered) p.fillRounded(bounds_, theme::controlRadius, down ? theme::controlDown : theme::controlHover);
        p.text(text_, bounds_, TextStyle::BodyStrong, hovered ? theme::text : theme::accentPillText, Align::Center);
    }
private:
    std::wstring text_;
};

class GlassTitle::MenuButton : public IconButton {
public:
    MenuButton() : IconButton(Icon::Menu) {}
    void setPoint(bool on) {
        if (on == point_) return;
        point_ = on;
        repaint();
    }
protected:
    void paintButton(Painter& p, bool hovered, bool down) override {
        IconButton::paintButton(p, hovered, down);
        if (point_) p.circle({bounds_.right() - 6, bounds_.y + 7}, 3, theme::accentBar);
    }
private:
    bool point_ = false;
};

GlassTitle::GlassTitle() {
    update_ = emplace<WordButton>();
    update_->setVisible(false);
    update_->onClick = [this] { if (onUpdate) onUpdate(); };
    menu_ = emplace<MenuButton>();
    menu_->onClick = [this] { if (onMenu) onMenu(window()->toScreen({menu_->bounds().x, bounds_.y, menu_->bounds().w, bounds_.h})); };
    playlist_ = emplace<IconButton>(Icon::PlaylistFile);
    playlist_->setTooltip(L"Playlist (L)");
    playlist_->onClick = [this] { if (onPlaylist) onPlaylist(); };
    captions_ = emplace<CaptionButtons>();
}

void GlassTitle::setTitle(std::wstring title) {
    if (title == title_) return;
    title_ = std::move(title);
    invalidate(name_);
}

void GlassTitle::setUpdate(std::wstring text, std::wstring tooltip) {
    update_->setTooltip(std::move(tooltip));
    if (text == updateText_) return;
    updateText_ = std::move(text);
    update_->setText(updateText_);
    layout();
    invalidate();
}

void GlassTitle::setActive(bool active) {
    captions_->setActive(active);
    if (active == active_) return;
    active_ = active;
    invalidate(name_);
}

void GlassTitle::setMaximized(bool maximized) {
    captions_->setMaximized(maximized);
    if (maximized == maximized_) return;
    maximized_ = maximized;
    layout();
}

bool GlassTitle::hitTest(Point p) const { return bounds_.contains(p) || captions_->bounds().contains(p); }

bool GlassTitle::isDragArea(Point p) const {
    if (!shown() || !bounds_.contains(p) || captions_->bounds().contains(p)) return false;
    const auto on = [p](const Widget* button) { return button->visible() && button->hitTest(p); };
    return !on(update_) && !on(menu_) && !on(playlist_);
}

std::wstring GlassTitle::tooltipAt(Point at) const {
    for (const Widget* part : std::initializer_list<const Widget*>{update_, menu_, playlist_, captions_})
        if (part->visible() && part->hitTest(at)) return part->tooltipAt(at);
    return {};
}

void GlassTitle::layout() {
    const float middle = bounds_.y + bounds_.h / 2, out = maximized_ ? theme::glassInset : 0;
    const auto button = [middle](float x, float w) { return Rect{x, middle - kButton / 2, w, kButton}; };
    float right = bounds_.right() - kEdge - captions_->preferredWidth();
    captions_->setBounds({right, bounds_.y - out, bounds_.right() + out - right, middle + CaptionButtons::kHeight / 2 - bounds_.y + out});
    playlist_->setBounds(button(right -= kButton + kGap, kButton));
    menu_->setBounds(button(right -= kButton, kButton));

    const float left = bounds_.x + kPadding + kTile + kGap, words = update_->preferredWidth();
    const bool fits = !updateText_.empty() && right - words - kGap - left >= kLeastName;
    update_->setVisible(fits);
    menu_->setPoint(!fits && !updateText_.empty());
    menu_->setTooltip(fits || updateText_.empty() ? L"Menu (Alt)" : L"Menu (Alt). " + updateText_ + L": see Help");
    if (fits) update_->setBounds(button(right -= words, words));
    name_ = {left, bounds_.y, std::max(0.0f, right - kGap - left), bounds_.h};
}

void GlassTitle::paint(Painter& p) {
    Layer::paint(p);
    drawAppTile(p, {bounds_.x + kPadding, bounds_.y + (bounds_.h - kTile) / 2, kTile, kTile});
    p.text(title_, name_, TextStyle::Title, active_ ? theme::text : theme::textQuiet);
}

void GlassTitle::places(const PlaceSink& say) const {
    if (!shown()) return;
    say("title", name_);
    if (update_->visible()) say("update", update_->bounds());
    say("menu", menu_->bounds());
    say("switch", playlist_->bounds());
    say("minimize", captions_->buttonBounds(CaptionButtons::Button::Minimize));
    say("maximize", captions_->buttonBounds(CaptionButtons::Button::Maximize));
    say("close", captions_->buttonBounds(CaptionButtons::Button::Close));
}

}  // namespace atom
