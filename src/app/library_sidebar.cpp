#include "app/library_sidebar.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace atom {
namespace {

using namespace ui;

constexpr float kRow = 24, kHeading = 20, kTop = 8, kPreviewWidth = 192, kPreviewHeight = 108, kPreviewGap = 14, kSmallestPreview = 54;

struct Entry { Section section; const wchar_t* name; Icon icon; float y; };
constexpr float kFirstGroup = kTop + kHeading, kSecondHeading = kFirstGroup + kRow + 8, kSecondGroup = kSecondHeading + kHeading;
constexpr Entry kEntries[] = {
    {Section::Playlist, L"Playlist", Icon::PlaylistFile, kFirstGroup},
    {Section::Videos, L"Videos", Icon::Film, kSecondGroup},
    {Section::Music, L"Music", Icon::Music, kSecondGroup + kRow},
    {Section::Downloads, L"Downloads", Icon::Download, kSecondGroup + 2 * kRow},
};
constexpr float kListBottom = kSecondGroup + 3 * kRow;

void paintPill(Painter& p, Rect row, size_t count, bool selected) {
    const std::wstring text = std::to_wstring(count);
    const float w = std::max(24.0f, std::ceil(measureText(text, TextStyle::Heading)) + 14);
    const Rect pill{row.right() - 9 - w, row.y + 5, w, 14};
    p.fillRounded(pill, 7, selected ? theme::text : theme::pill);
    p.text(text, pill, TextStyle::Heading, selected ? rgb(0x303030) : theme::text, Align::Center);
}

}  // namespace

const wchar_t* sectionName(Section section) { return kEntries[static_cast<int>(section)].name; }

void LibrarySidebar::select(Section section) {
    if (section == selected_) return;
    selected_ = section;
    invalidate();
}

void LibrarySidebar::setCount(size_t count) {
    if (count == count_) return;
    count_ = count;
    invalidate();
}

void LibrarySidebar::setPreview(bool shown) {
    if (shown == preview_) return;
    preview_ = shown;
    invalidate();
}

void LibrarySidebar::setWindowActive(bool active) {
    if (active == windowActive_) return;
    windowActive_ = active;
    invalidate();
}

Rect LibrarySidebar::previewSlot() const {
    const float room = bounds_.h - kListBottom - 2 * kPreviewGap;
    if (!preview_ || room < kSmallestPreview) return {};
    const float h = std::min(kPreviewHeight, std::floor(room / 9) * 9), w = h / kPreviewHeight * kPreviewWidth;
    return {bounds_.x + std::floor((bounds_.w - w) / 2), bounds_.bottom() - kPreviewGap - h, w, h};
}

int LibrarySidebar::entryAt(Point p) const {
    if (!bounds_.contains(p)) return -1;
    const float y = p.y - bounds_.y;
    for (int i = 0; i < static_cast<int>(std::size(kEntries)); ++i) if (y >= kEntries[i].y && y < kEntries[i].y + kRow) return i;
    return -1;
}

void LibrarySidebar::paint(Painter& p) {
    p.fill(bounds_, theme::sidebar);
    const float edge = bounds_.right() - 0.5f;
    for (const auto& [text, y] : {std::pair{L"LIBRARY", kTop}, std::pair{L"MY COMPUTER", kSecondHeading}})
        p.text(text, {bounds_.x + 10, bounds_.y + y, bounds_.w - 20, kHeading}, TextStyle::Heading, theme::sidebarHeading);
    for (const Entry& e : kEntries) {
        const Rect row{bounds_.x, bounds_.y + e.y, bounds_.w - 1, kRow};
        const bool on = e.section == selected_, hover = hot_ == &e - kEntries;
        if (on) p.fill(row, windowActive_ ? theme::selection : theme::selectionInactive);
        else if (hover) p.fill(row, rgb(0x363636));
        p.icon(e.icon, {row.x + 20, row.y + 4, 16, 16}, on ? theme::glyphOn : theme::glyph);
        p.text(e.name, {row.x + 43, row.y, 120, kRow}, TextStyle::Body, on ? theme::glyphOn : theme::text);
        if (e.section == Section::Playlist) paintPill(p, row, count_, on);
    }
    if (const Rect slot = previewSlot(); slot.w > 0) {       // the picture itself is a child window on top
        p.fill(slot.inset(-1, -1), theme::divider);
        p.fill(slot, rgb(0x000000));
    }
    p.line({edge, bounds_.y}, {edge, bounds_.bottom()}, theme::divider);
}

std::wstring LibrarySidebar::tooltipAt(Point p) const { return previewSlot().contains(p) ? L"Back to the video" : L""; }

HCURSOR LibrarySidebar::cursorAt(Point p) const { return previewSlot().contains(p) ? LoadCursorW(nullptr, IDC_HAND) : nullptr; }

bool LibrarySidebar::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    if (const int i = entryAt(e.pos); i >= 0) {
        if (onSelect) onSelect(kEntries[i].section);
    } else if (previewSlot().contains(e.pos) && onPreviewClick) {
        onPreviewClick();
    }
    return true;
}

void LibrarySidebar::onMouseMove(const MouseEvent& e) {
    const int i = entryAt(e.pos);
    if (i == hot_) return;
    hot_ = i;
    invalidate();
}

void LibrarySidebar::onMouseLeave() {
    if (std::exchange(hot_, -1) >= 0) invalidate();
}

}  // namespace atom
