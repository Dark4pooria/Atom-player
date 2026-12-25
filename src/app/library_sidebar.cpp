#include "app/library_sidebar.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "app/library_rows.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kInset = 7, kSmallInset = 6, kPadding = 8, kIcon = 16, kEntry = 28, kEntryRadius = 8, kTile = 26, kTileLeft = 11, kTileTop = 9;
constexpr float kPillHeight = 17, kPillPadding = 8, kVolumeStep = 5;
constexpr float kCardRadius = 11, kCardPadding = 7, kCardGap = 14, kCardBelow = 9, kSlotRadius = 7, kSlotHeight = 76, kNameLeft = 10, kName = 16, kEnlarge = 14;
constexpr float kVideoCard = kCardPadding + kSlotHeight + 6 + kName + 8, kSoundCard = kTile + 2 * kCardPadding, kNameCard = kName + 2 * kCardPadding;

struct Entry { const wchar_t* name; Icon icon; float y, smallY; };                      // from the top of the glass
constexpr Entry kEntries[] = {
    {L"Playlist", Icon::PlaylistFile, 45, 45}, {L"Videos", Icon::Film, 104, 90}, {L"Music", Icon::Music, 132, 118}, {L"Downloads", Icon::Download, 160, 146}};
constexpr float kCaption = 85, kCaptionHeight = 15, kSmallLine = 81.5f, kEntriesBottom = 188;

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

void LibrarySidebar::setRunning(Running running, std::wstring name) {
    if (running == running_ && name == name_) return;
    running_ = running;
    name_ = std::move(name);
    invalidate();
}

void LibrarySidebar::setWindowActive(bool active) {
    if (active == windowActive_) return;
    windowActive_ = active;
    invalidate();
}

// ---- places ------------------------------------------------------------------------------------------------------

Rect LibrarySidebar::glass() const {
    return {bounds_.x + theme::margin, bounds_.y + theme::margin, std::max(0.0f, bounds_.w - theme::margin - theme::gap), std::max(0.0f, bounds_.h - 2 * theme::margin)};
}

bool LibrarySidebar::narrow() const { return glass().w < theme::sidebarWide; }

Rect LibrarySidebar::entryBounds(int i) const {
    const Rect g = glass();
    return narrow() ? Rect{g.x + kSmallInset, g.y + kEntries[i].smallY, g.w - 2 * kSmallInset, kEntry} : Rect{g.x + kInset, g.y + kEntries[i].y, g.w - 2 * kInset, kEntry};
}

Rect LibrarySidebar::card() const {
    if (running_ == Running::Nothing || narrow()) return {};
    const Rect g = glass();
    const float bottom = g.bottom() - kCardBelow, room = bottom - g.y - kEntriesBottom - kCardGap;
    for (const float h : {running_ == Running::Video ? kVideoCard : kSoundCard, kNameCard})
        if (h <= room) return {g.x + kInset, bottom - h, g.w - 2 * kInset, h};
    return {};
}

Rect LibrarySidebar::previewSlot() const {
    const Rect c = card();
    return running_ == Running::Video && c.h == kVideoCard ? Rect{c.x + kCardPadding, c.y + kCardPadding, c.w - 2 * kCardPadding, kSlotHeight} : Rect{};
}

bool LibrarySidebar::isHead(Point p) const { return bounds_.contains(p) && p.y < entryBounds(0).y; }

int LibrarySidebar::partAt(Point p) const {
    for (int i = 0; i < static_cast<int>(std::size(kEntries)); ++i) if (entryBounds(i).contains(p)) return i;
    return card().contains(p) ? kCard : kNothing;
}

void LibrarySidebar::places(const PlaceSink& sink) const {
    constexpr const char* names[] = {"nav0", "nav1", "nav2", "nav3"};
    for (int i = 0; i < static_cast<int>(std::size(kEntries)); ++i) sink(names[i], entryBounds(i));
    if (const Rect c = card(); c.w > 0) sink("card", c);
    if (const Rect slot = previewSlot(); slot.w > 0) sink("picture", slot);
}

// ---- painting ----------------------------------------------------------------------------------------------------

void LibrarySidebar::paintEntry(Painter& p, int i) const {
    const Rect r = entryBounds(i);
    const bool on = i == static_cast<int>(selected_), blue = on && windowActive_;
    if (blue) {
        drawAccentShadow(p, r, kEntryRadius);
        p.fillRounded(r, kEntryRadius, theme::accent);
        fillTopLight(p, r, kEntryRadius, theme::accentEdge);
    } else if (on || hot_ == i) {
        p.fillRounded(r, kEntryRadius, on ? theme::controlHover : theme::controlDown);
    }
    const float left = narrow() ? r.x + (r.w - kIcon) / 2 : r.x + kPadding;
    p.icon(kEntries[i].icon, {left, r.y + (r.h - kIcon) / 2, kIcon, kIcon}, blue ? theme::onAccent : theme::sidebarIcon);
    if (narrow()) return;
    float right = r.right() - kPadding;
    if (i == static_cast<int>(Section::Playlist)) {
        const std::wstring count = std::to_wstring(count_);
        const float w = std::ceil(measureText(count, TextStyle::Heading)) + 2 * kPillPadding;
        const Rect pill{right - w, r.y + (r.h - kPillHeight) / 2, w, kPillHeight};
        p.fillRounded(pill, pill.h / 2, blue ? theme::countPill : theme::countPillQuiet);
        p.text(count, pill, TextStyle::Heading, blue ? theme::countPillText : theme::sidebarText, Align::Center);
        right = pill.x - kPadding;
    }
    const float words = left + kIcon + kPadding;
    p.text(kEntries[i].name, {words, r.y, right - words, r.h}, TextStyle::Medium, blue ? theme::onAccent : theme::sidebarText);
}

void LibrarySidebar::paintCard(Painter& p) const {
    const Rect c = card(), slot = previewSlot();
    if (c.w <= 0) return;
    p.fillRounded(c, kCardRadius, theme::card);
    p.strokeRounded(c, kCardRadius, theme::cardEdge);
    Rect line{c.x + kNameLeft, slot.w > 0 ? slot.bottom() + 6 : c.y + (c.h - kName) / 2, c.w - 2 * kNameLeft, kName};
    if (running_ == Running::Sound && c.h == kSoundCard) {
        const Rect tile{c.x + kCardPadding, c.y + kCardPadding, kTile, kTile};
        p.fillRounded(tile, kEntryRadius, theme::tileMusic);
        p.icon(Icon::Music, tile.centered(kIcon, kIcon), theme::music);
        line = {tile.right() + kPadding, line.y, line.right() - tile.right() - kPadding, line.h};
    }
    const Rect enlarge{line.right() - kEnlarge, line.y + 1, kEnlarge, kEnlarge};
    p.icon(Icon::Enlarge, enlarge, hot_ == kCard ? theme::glyph : theme::textQuiet);
    p.text(name_, {line.x, line.y, enlarge.x - 6 - line.x, line.h}, TextStyle::Medium, theme::text);
    if (slot.w > 0) punchHole(p, slot, kSlotRadius);            // the picture itself lies behind the window's own pixels
}

void LibrarySidebar::paint(Painter& p) {
    const Rect g = glass();
    p.gradient(g, theme::sheetRadius, theme::sidebarTop, theme::sidebarBottom);
    p.strokeRounded(g, theme::sheetRadius, theme::sidebarEdge);
    const Rect tile{narrow() ? g.x + (g.w - kTile) / 2 : g.x + kTileLeft, g.y + kTileTop, kTile, kTile};
    drawAppTile(p, tile);
    if (narrow()) {
        const Rect r = entryBounds(0);
        p.line({r.x + 4, g.y + kSmallLine}, {r.right() - 4, g.y + kSmallLine}, theme::sidebarEdge);
    } else {
        p.text(L"Atom Player", {tile.right() + kPadding, tile.y, g.right() - tile.right() - 2 * kPadding, tile.h}, TextStyle::Name, windowActive_ ? theme::text : theme::textQuiet);
        p.text(L"My computer", {g.x + kInset + kPadding, g.y + kCaption, g.w - 2 * (kInset + kPadding), kCaptionHeight}, TextStyle::Heading, theme::sidebarCaption);
    }
    for (int i = 0; i < static_cast<int>(std::size(kEntries)); ++i) paintEntry(p, i);
    paintCard(p);
}

// ---- mouse -------------------------------------------------------------------------------------------------------

std::wstring LibrarySidebar::tooltipAt(Point p) const {
    const int part = partAt(p);
    if (part == kCard) return running_ == Running::Video ? L"Back to the video (L)" : L"Show it in the whole window (L)";
    if (part == kNothing || !narrow()) return L"";
    if (part != static_cast<int>(Section::Playlist)) return kEntries[part].name;
    return L"Playlist, " + filesText(count_);
}

HCURSOR LibrarySidebar::cursorAt(Point p) const { return partAt(p) == kCard ? LoadCursorW(nullptr, IDC_HAND) : nullptr; }

bool LibrarySidebar::onMouseDown(const MouseEvent& e) {
    const int part = partAt(e.pos);
    if (e.right) return part == kCard;
    if (!e.left) return false;
    if (part == kCard && onCardClick) onCardClick();
    else if (part != kCard && part != kNothing && onSelect) onSelect(static_cast<Section>(part));
    return true;
}

void LibrarySidebar::onMouseUp(const MouseEvent& e) {
    if (e.right && partAt(e.pos) == kCard && onCardMenu) onCardMenu(e.pos);
}

void LibrarySidebar::setHot(int part) {
    if (part == hot_) return;
    hot_ = part;
    invalidate();
}

void LibrarySidebar::onMouseMove(const MouseEvent& e) { setHot(partAt(e.pos)); }
void LibrarySidebar::onMouseLeave() { setHot(kNothing); }

bool LibrarySidebar::onWheel(const MouseEvent& e) {
    if (partAt(e.pos) != kCard) return false;
    const float change = wheelRest_ + e.wheel * kVolumeStep, whole = std::trunc(change);
    wheelRest_ = change - whole;
    if (whole != 0 && onCardWheel) onCardWheel(static_cast<int>(whole));
    return true;
}

}  // namespace atom
