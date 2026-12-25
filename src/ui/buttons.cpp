#include "ui/controls.h"
#include "ui/internal.h"

namespace ui {
namespace {

constexpr float kIconSize = 16;

bool sameItem(const ButtonGroup::Item& a, const ButtonGroup::Item& b) {
    return a.id == b.id && a.icon == b.icon && a.text == b.text && a.tooltip == b.tooltip && a.on == b.on && a.enabled == b.enabled && a.width == b.width;
}

void paintPlain(Painter& p, Rect r, float radius, bool hovered, bool down) {
    p.fillRounded(r, radius, down ? theme::controlDown : hovered ? theme::controlHover : theme::button);
    p.strokeRounded(r, radius, theme::buttonEdge);
}

}  // namespace

void paintKnob(Painter& p, Point center, float radius, bool enabled) {
    p.circle({center.x, center.y + 0.5f}, radius + 1, theme::knobRim);
    p.circle(center, radius, enabled ? theme::knob : theme::knobDisabled);
}

void paintAccent(Painter& p, Rect r, float radius, bool hovered, bool down) {
    drawAccentShadow(p, r, radius);
    p.fillRounded(r, radius, down ? theme::accentDown : hovered ? theme::accentHover : theme::accent);
    if (!down) fillTopLight(p, r, radius, theme::accentEdge);
}

// ---- Label -----------------------------------------------------------------------------------------------------

void Label::setText(std::wstring t) {
    if (t == text) return;
    text = std::move(t);
    invalidate();
}

void Label::paint(Painter& p) {
    const Color c = enabled_ ? color : theme::textDisabled;
    if (wrap) p.textWrapped(text, bounds_, style, c, align);
    else p.text(text, bounds_, style, c, align);
}

// ---- ButtonGroup -----------------------------------------------------------------------------------------------

void ButtonGroup::setItems(std::vector<Item> items) {
    items_ = std::move(items);
    hot_ = down_ = -1;
    invalidate();
}

void ButtonGroup::update(int id, std::function<void(Item&)> change) {
    for (Item& item : items_) {
        if (item.id != id) continue;
        Item changed = item;
        change(changed);
        if (sameItem(item, changed)) return;
        item = std::move(changed);
        invalidate();
        return;
    }
}

float ButtonGroup::preferredWidth() const {
    float w = 0;
    for (const Item& item : items_) w += item.width;
    return w;
}

int ButtonGroup::indexAt(Point p) const {
    if (!bounds_.contains(p)) return -1;
    float right = bounds_.x;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i)
        if (p.x < (right += items_[i].width)) return i;
    return -1;
}

void ButtonGroup::paint(Painter& p) {
    const float h = hairline(p), radius = theme::controlRadius;
    if (!flat) paintPlain(p, bounds_, radius, false, false);
    float x = bounds_.x;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const Item& item = items_[i];
        const Rect cell{x, bounds_.y, item.width, bounds_.h};
        x += item.width;
        const bool usable = enabled_ && item.enabled;
        const bool down = usable && down_ == i && hot_ == i, hover = usable && hot_ == i && (down_ < 0 || down_ == i);
        if (down || hover || (item.on && !flat)) {
            const Color body = down ? theme::controlDown : hover ? theme::controlHover : theme::accentPill;
            p.pushClip(cell);
            p.fillRounded(flat ? cell : bounds_.inset(h, h), flat ? radius : radius - h, body);
            p.popClip();
        }
        if (i > 0 && !flat) p.line({cell.x + h / 2, bounds_.y + h}, {cell.x + h / 2, bounds_.bottom() - h}, theme::buttonEdge);
        const Color ink = !usable ? theme::glyphDisabled : !item.on ? theme::glyph : hover ? theme::accentPillText : theme::accentText;
        if (item.icon) p.icon(*item.icon, cell.centered(kIconSize, kIconSize), ink);
        else p.text(item.text, cell, TextStyle::Heading, ink, Align::Center);
    }
}

std::wstring ButtonGroup::tooltipAt(Point p) const {
    const int i = indexAt(p);
    return i < 0 ? tooltip_ : items_[i].tooltip;
}

bool ButtonGroup::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    const int i = indexAt(e.pos);
    hot_ = i;
    down_ = i >= 0 && items_[i].enabled ? i : -1;
    invalidate();
    return true;
}

void ButtonGroup::onMouseMove(const MouseEvent& e) {
    const int i = indexAt(e.pos);
    if (i == hot_) return;
    hot_ = i;
    invalidate();
}

void ButtonGroup::onMouseUp(const MouseEvent& e) {
    if (!e.left) return;
    const int pressed = std::exchange(down_, -1);
    hot_ = indexAt(e.pos);
    invalidate();
    if (pressed >= 0 && pressed == hot_ && items_[pressed].enabled && onClick) onClick(items_[pressed].id);
}

void ButtonGroup::onMouseLeave() { hot_ = -1; invalidate(); }
void ButtonGroup::onCaptureLost() { down_ = -1; invalidate(); }

void ButtonGroup::setEnabled(bool enabled) {
    if (enabled == enabled_) return;
    onCaptureLost();                              // while disabled the release never arrives
    Widget::setEnabled(enabled);
}

// ---- Button ----------------------------------------------------------------------------------------------------

struct Button::Body : Widget {
    explicit Body(Button& b) : button(b) {}
    Button& button;
    bool hitTest(Point) const override { return false; }
    void paint(Painter& p) override { button.paintBody(p); }
};

void Button::paintBody(Painter& p) {
    const bool hover = enabled_ && hovered();
    paintButton(p, hover, hover && down_);
}

Button::Button(bool withShadow) : body_(emplace<Body>(*this)), reach_(withShadow ? shadowReach : 0) {}

void Button::repaint() { body_->invalidate(); }
void Button::layout() { body_->setBounds(bounds_.inset(-reach_, -reach_)); }

void Button::setVisible(bool visible) {
    if (visible == visible_) return;
    repaint();                                    // one of the two calls sees the button visible
    Widget::setVisible(visible);
    repaint();
}

void Button::setEnabled(bool enabled) {
    if (enabled == enabled_) return;
    down_ = false;                                // while disabled the release never arrives
    Widget::setEnabled(enabled);
    repaint();
}

bool Button::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    down_ = true;
    repaint();
    return true;
}

void Button::onMouseUp(const MouseEvent& e) {
    if (!e.left || !std::exchange(down_, false)) return;
    repaint();
    if (hitTest(e.pos) && onClick) onClick();
}

void Button::onMouseEnter() { repaint(); }
void Button::onMouseLeave() { repaint(); }
void Button::onCaptureLost() { down_ = false; repaint(); }

// ---- PushButton ------------------------------------------------------------------------------------------------

namespace {
constexpr float kPushIcon = 14, kPushGap = 5, kPushPadding = 14, kPushPaddingWithIcon = 11, kPushLeast = 68;
TextStyle pushStyle(bool isDefault) { return isDefault ? TextStyle::BodyStrong : TextStyle::Medium; }
}  // namespace

void PushButton::setText(std::wstring t) {
    if (t == text) return;
    text = std::move(t);
    repaint();
}

float PushButton::preferredWidth() const {
    const float words = std::ceil(measureText(text, pushStyle(isDefault)));
    return std::max(kPushLeast, icon ? words + kPushIcon + kPushGap + 2 * kPushPaddingWithIcon : words + 2 * kPushPadding);
}

void PushButton::paintButton(Painter& p, bool hovered, bool down) {
    const bool blue = isDefault && enabled_;
    if (blue) paintAccent(p, bounds_, theme::controlRadius, hovered, down);
    else paintPlain(p, bounds_, theme::controlRadius, hovered, down);
    const Color ink = !enabled_ ? theme::textDisabled : blue ? theme::onAccent : theme::text;
    if (!icon) {
        p.text(text, bounds_.inset(6, 0), pushStyle(isDefault), ink, Align::Center);
        return;
    }
    const float words = std::min(std::ceil(measureText(text, pushStyle(isDefault))), bounds_.w - kPushIcon - kPushGap - 6);
    const float left = bounds_.x + (bounds_.w - kPushIcon - kPushGap - words) / 2;
    p.icon(*icon, {left, bounds_.y + (bounds_.h - kPushIcon) / 2, kPushIcon, kPushIcon}, ink);
    p.text(text, {left + kPushIcon + kPushGap, bounds_.y, words + 1, bounds_.h}, pushStyle(isDefault), ink);
}

// ---- PlayButton ------------------------------------------------------------------------------------------------

void PlayButton::setPlaying(bool playing) {
    if (playing == playing_) return;
    playing_ = playing;
    repaint();
}

bool PlayButton::hitTest(Point p) const {
    const float radius = std::min(bounds_.w, bounds_.h) / 2;
    return std::hypot(p.x - bounds_.x - bounds_.w / 2, p.y - bounds_.y - bounds_.h / 2) <= radius;
}

void PlayButton::paintButton(Painter& p, bool hovered, bool down) {
    const float radius = std::min(bounds_.w, bounds_.h) / 2;
    if (enabled_) paintAccent(p, bounds_, radius, hovered, down);
    else p.fillRounded(bounds_, radius, theme::button);
    p.icon(playing_ ? Icon::Pause : Icon::Play, bounds_.centered(kIconSize, kIconSize), enabled_ ? theme::onAccent : theme::glyphDisabled);
}

// ---- IconButton ------------------------------------------------------------------------------------------------

void IconButton::setIcon(Icon icon) {
    if (icon == icon_) return;
    icon_ = icon;
    repaint();
}

void IconButton::setOn(bool on) {
    if (on == on_) return;
    on_ = on;
    repaint();
}

bool IconButton::hitTest(Point p) const { return bounds_.contains(p) || bounds_.centered(size_, size_).inset(-hitInset, -hitInset).contains(p); }

void IconButton::paintButton(Painter& p, bool hovered, bool down) {
    if (hovered) p.fillRounded(bounds_, theme::controlRadius, down ? theme::controlDown : theme::controlHover);
    const Color ink = !enabled_ ? theme::glyphDisabled : !on_ ? theme::glyph : hovered ? theme::accentPillText : theme::accentText;
    p.icon(icon_, bounds_.centered(size_, size_), ink);
}

// ---- Checkbox --------------------------------------------------------------------------------------------------

void Checkbox::setChecked(bool on) {
    if (on == on_) return;
    on_ = on;
    invalidate();
}

void Checkbox::paint(Painter& p) {
    const Rect box{bounds_.x + 1, bounds_.y + (bounds_.h - 14) / 2, 14, 14};
    constexpr float radius = 4;
    p.fillRounded(box, radius, !on_ || !enabled_ ? (down_ ? theme::controlHover : theme::field) : down_ ? theme::accentDown : theme::accent);
    if (!on_ || !enabled_) p.strokeRounded(box, radius, theme::checkEdge);
    if (on_) p.icon(Icon::Check, box.inset(1, 1), enabled_ ? theme::onAccent : theme::glyphDisabled);
    p.text(text, {box.right() + 7, bounds_.y, bounds_.right() - box.right() - 7, bounds_.h}, TextStyle::Body, enabled_ ? theme::text : theme::textDisabled);
}

bool Checkbox::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    down_ = true;
    invalidate();
    return true;
}

void Checkbox::onMouseUp(const MouseEvent& e) {
    if (!e.left || !std::exchange(down_, false)) return;
    invalidate();
    if (!bounds_.contains(e.pos)) return;
    on_ = !on_;
    if (onChange) onChange(on_);
}

// ---- Tabs ------------------------------------------------------------------------------------------------------

namespace {

constexpr float kTabPadding = 14;

// Right edges of the tabs; spare width is shared equally.
std::vector<float> tabEdges(const std::vector<std::wstring>& names, Rect bounds) {
    std::vector<float> edges;
    float x = 0;
    for (const auto& name : names) edges.push_back(x += std::ceil(measureText(name, TextStyle::Medium)) + 2 * kTabPadding);
    const float spare = names.empty() ? 0 : (bounds.w - x) / names.size();
    for (size_t i = 0; i < edges.size(); ++i) edges[i] = bounds.x + edges[i] + spare * (i + 1);
    return edges;
}

}  // namespace

void Tabs::select(int i) {
    if (i == selected_ || i < 0 || i >= static_cast<int>(names_.size())) return;
    selected_ = i;
    invalidate();
}

float Tabs::preferredWidth() const {
    float w = 0;
    for (const auto& name : names_) w += std::ceil(measureText(name, TextStyle::Medium)) + 2 * kTabPadding;
    return w;
}

void Tabs::paint(Painter& p) {
    const std::vector<float> edges = tabEdges(names_, bounds_);
    p.fillRounded(bounds_, theme::controlRadius, theme::segments);
    float x = bounds_.x;
    for (int i = 0; i < static_cast<int>(names_.size()); ++i) {
        const Rect cell{x, bounds_.y, edges[i] - x, bounds_.h};
        if (i == selected_) p.fillRounded(cell.inset(2, 2), theme::controlRadius - 2, theme::segmentOn);
        p.text(names_[i], cell, TextStyle::Medium, enabled_ ? theme::text : theme::textDisabled, Align::Center);
        x = edges[i];
    }
}

bool Tabs::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    const std::vector<float> edges = tabEdges(names_, bounds_);
    const int i = static_cast<int>(std::upper_bound(edges.begin(), edges.end(), e.pos.x) - edges.begin());
    if (i == selected_ || i >= static_cast<int>(names_.size())) return true;
    select(i);
    if (onSelect) onSelect(i);
    return true;
}

// ---- Dropdown --------------------------------------------------------------------------------------------------

void Dropdown::setItems(std::vector<std::wstring> items, int selected) {
    if (open_ && items != items_) dismissMenus();
    items_ = std::move(items);
    selected_ = selected;
    invalidate();
}

void Dropdown::select(int i) {
    if (i == selected_) return;
    selected_ = i;
    invalidate();
}

void Dropdown::paint(Painter& p) {
    paintPlain(p, bounds_, theme::controlRadius, false, false);
    const bool chosen = selected_ >= 0 && selected_ < static_cast<int>(items_.size());
    const Rect arrow{bounds_.right() - 19, bounds_.y, 12, bounds_.h};
    p.icon(Icon::ChevronUpDown, arrow.centered(12, 12), enabled_ ? theme::textSecondary : theme::glyphDisabled);
    p.text(chosen ? items_[selected_] : placeholder, {bounds_.x + 10, bounds_.y, bounds_.w - 32, bounds_.h}, TextStyle::Body,
           !enabled_ ? theme::textDisabled : chosen ? theme::text : theme::textSecondary);
}

bool Dropdown::onMouseDown(const MouseEvent& e) {
    if (!e.left || items_.empty()) return false;
    std::vector<MenuItem> menu;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) menu.push_back({.id = i + 1, .text = items_[i], .checked = i == selected_});
    const RECT box = window()->toScreen(bounds_);
    open_ = true;
    const int chosen = trackMenuBeside(window()->hwnd(), box, menu, nullptr, box.right - box.left).id - 1;
    open_ = false;
    if (chosen < 0) return true;
    select(chosen);
    if (onSelect) onSelect(chosen);
    return true;
}

// ---- ProgressBar -----------------------------------------------------------------------------------------------

void ProgressBar::setValue(double fraction) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    if (std::abs(fraction - value_) * bounds_.w < 0.25 && fraction != 1) return;
    value_ = fraction;
    invalidate();
}

void ProgressBar::paint(Painter& p) {
    constexpr float kHeight = 6;
    const Rect bar = bounds_.centered(bounds_.w, std::min(bounds_.h, kHeight));
    p.fillRounded(bar, bar.h / 2, theme::track);
    const float w = static_cast<float>(bar.w * value_);
    if (w > 0.5f) p.fillRounded({bar.x, bar.y, std::max(w, bar.h), bar.h}, bar.h / 2, theme::accentBar);
}

}  // namespace ui
