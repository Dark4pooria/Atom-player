#include "ui/controls.h"
#include "ui/internal.h"

namespace ui {
namespace {

constexpr float kIconSize = 16;

struct Face { Color top, bottom; };
constexpr Face kNormal{theme::buttonTop, theme::buttonBottom}, kHover{theme::buttonHoverTop, theme::buttonHoverBottom},
               kDown{theme::buttonDownTop, theme::buttonDownBottom}, kOn{theme::buttonOnTop, theme::buttonOnBottom};

bool sameItem(const ButtonGroup::Item& a, const ButtonGroup::Item& b) {
    return a.id == b.id && a.icon == b.icon && a.text == b.text && a.tooltip == b.tooltip && a.on == b.on && a.enabled == b.enabled && a.width == b.width;
}

}  // namespace

void paintRaised(Painter& p, Rect r, float radius, Color top, Color bottom) {
    const float h = hairline(p);
    const Rect inner = r.inset(h, h);
    p.fillRounded(r, radius, black(0.45f));
    p.gradient(inner, radius - h, top, bottom);
    p.line({inner.x + radius - h, inner.y + h / 2}, {inner.right() - radius + h, inner.y + h / 2}, white(0.09f));
}

void paintKnob(Painter& p, Point center, float radius, bool enabled) {
    p.circle({center.x, center.y + 0.5f}, radius + 1, black(0.35f));
    p.circle(center, radius, enabled ? theme::knob : theme::glyphDisabled);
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
    const float h = hairline(p), radius = theme::radius;
    const Rect inner = bounds_.inset(h, h);
    if (!flat) paintRaised(p, bounds_, radius, kNormal.top, kNormal.bottom);

    float x = bounds_.x;
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const Item& item = items_[i];
        const Rect cell{x, bounds_.y, item.width, bounds_.h};
        x += item.width;
        const bool usable = enabled_ && item.enabled;
        const bool down = usable && down_ == i && hot_ == i, hover = usable && hot_ == i && (down_ < 0 || down_ == i);
        if (flat) {
            if (item.on || hover) p.fillRounded(cell.inset(1, 1), radius, white(down ? 0.08f : item.on ? 0.24f : 0.13f));
        } else {
            if (down || item.on || hover) {
                const Face& face = down ? kDown : item.on ? kOn : kHover;
                p.pushClip(cell);
                p.gradient(inner, radius - h, face.top, face.bottom);
                p.popClip();
            }
            if (i > 0) p.line({cell.x + h / 2, inner.y}, {cell.x + h / 2, inner.bottom()}, theme::buttonEdge);
        }
        const Color ink = !usable ? theme::glyphDisabled : item.on || hover ? theme::glyphOn : theme::glyph;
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

// ---- PushButton ------------------------------------------------------------------------------------------------

void PushButton::setText(std::wstring t) {
    if (t == text) return;
    text = std::move(t);
    invalidate();
}

float PushButton::preferredWidth() const { return std::max(68.0f, std::ceil(measureText(text, TextStyle::Body)) + 28); }

void PushButton::paint(Painter& p) {
    const bool hover = enabled_ && hovered(), down = hover && down_;
    Face face = down ? kDown : hover ? kHover : kNormal;
    if (isDefault && enabled_ && !down) face = hover ? Face{rgb(0x7C7C7E), rgb(0x646466)} : kOn;
    paintRaised(p, bounds_, theme::radius + 1, face.top, face.bottom);
    p.text(text, bounds_.inset(6, 0), TextStyle::Body, enabled_ ? (isDefault ? theme::glyphOn : theme::text) : theme::textDisabled, Align::Center);
}

bool PushButton::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    down_ = true;
    invalidate();
    return true;
}

void PushButton::onMouseMove(const MouseEvent&) {}

void PushButton::onMouseUp(const MouseEvent& e) {
    if (!e.left || !std::exchange(down_, false)) return;
    invalidate();
    if (bounds_.contains(e.pos) && onClick) onClick();
}

void PushButton::onMouseEnter() { invalidate(); }
void PushButton::onMouseLeave() { invalidate(); }
void PushButton::onCaptureLost() { down_ = false; invalidate(); }

// ---- Checkbox --------------------------------------------------------------------------------------------------

void Checkbox::setChecked(bool on) {
    if (on == on_) return;
    on_ = on;
    invalidate();
}

void Checkbox::paint(Painter& p) {
    const Rect box{bounds_.x + 1, bounds_.y + (bounds_.h - 14) / 2, 14, 14};
    const Color top = on_ ? kOn.top : rgb(0x3C3C40), bottom = on_ ? kOn.bottom : rgb(0x2B2B2E);
    p.gradient(box, 3, down_ ? bottom : top, bottom);
    p.strokeRounded(box, 3, enabled_ ? theme::tabEdge : theme::panelEdge);
    if (on_) p.icon(Icon::Check, box.inset(1.5f, 1.5f), enabled_ ? theme::glyphOn : theme::glyphDisabled);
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
    for (const auto& name : names) edges.push_back(x += std::ceil(measureText(name, TextStyle::Body)) + 2 * kTabPadding);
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
    for (const auto& name : names_) w += std::ceil(measureText(name, TextStyle::Body)) + 2 * kTabPadding;
    return w;
}

void Tabs::paint(Painter& p) {
    const std::vector<float> edges = tabEdges(names_, bounds_);
    constexpr float radius = 5;
    float x = bounds_.x;
    for (int i = 0; i < static_cast<int>(names_.size()); ++i) {
        const Rect cell{x, bounds_.y, edges[i] - x, bounds_.h};
        p.pushClip(cell);
        if (i == selected_) p.gradient(bounds_, radius, rgb(0x737377), rgb(0x57575A));
        else p.gradient(bounds_, radius, rgb(0x44444A), rgb(0x303034));
        p.popClip();
        if (i > 0) p.line({cell.x, bounds_.y}, {cell.x, bounds_.bottom()}, theme::tabEdge);
        p.text(names_[i], cell, TextStyle::Body, enabled_ ? theme::glyphOn : theme::textDisabled, Align::Center);
        x = edges[i];
    }
    p.strokeRounded(bounds_, radius, theme::tabEdge);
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
    const Color edge = enabled_ ? theme::tabEdge : rgb(0x4E4E50);
    p.gradient(bounds_, theme::radius, rgb(0x47474D), rgb(0x2E2E32));
    p.strokeRounded(bounds_, theme::radius, edge);
    const bool chosen = selected_ >= 0 && selected_ < static_cast<int>(items_.size());
    const Rect arrow{bounds_.right() - 18, bounds_.y, 12, bounds_.h};
    p.icon(Icon::ChevronUpDown, arrow.centered(12, 12), enabled_ ? theme::glyphOn : theme::glyphDisabled);
    p.text(chosen ? items_[selected_] : placeholder, {bounds_.x + 8, bounds_.y, bounds_.w - 30, bounds_.h}, TextStyle::Body,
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
    const Rect bar = bounds_.centered(bounds_.w, std::min(bounds_.h, 8.0f));
    const float radius = bar.h / 2;
    p.fillRounded(bar, radius, theme::trough);
    p.strokeRounded(bar, radius, theme::troughEdge);
    const Rect done = bar.inset(1, 1);
    const float w = static_cast<float>(done.w * value_);
    if (w > 0.5f) p.gradient({done.x, done.y, std::max(w, done.h), done.h}, done.h / 2, rgb(0xD4D4D4), rgb(0x9C9C9C));
}

}  // namespace ui
