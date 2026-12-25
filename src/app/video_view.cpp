#include "app/video_view.h"

#include <algorithm>
#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr float kVolumeStep = 5, kTile = 112, kGap = 22, kLine = 28, kSide = 24;
constexpr float kTileRadius = 8 / 26.0f, kNote = 16 / 26.0f;            // of the tile, as in the playlist
constexpr Color kNoPicture = rgb(0x000000);

}  // namespace

void VideoView::refresh() {
    const PlayerState& player = app_.player();
    const bool opening = !player.loaded && !app_.stopped();             // what was on show stays until the next file is open
    const bool sound = opening ? sound_ : player.loaded && !player.hasVideo;
    std::wstring title = sound ? app_.title() : L"";
    if (sound == sound_ && title == title_) return;
    sound_ = sound;
    title_ = std::move(title);
    invalidate();
}

void VideoView::paint(Painter& p) {
    if (!sound_) return p.fill(bounds_, kNoPicture);
    p.fill(bounds_, theme::window);
    drawGlows(p, {bounds_.w, bounds_.h});
    const float side = std::floor(std::min(kTile, bounds_.h * 0.3f)), top = std::floor(bounds_.y + (bounds_.h - side - kGap - kLine) / 2);
    const Rect tile{bounds_.x + std::floor((bounds_.w - side) / 2), top, side, side};
    p.fillRounded(tile, std::round(side * kTileRadius), theme::tileMusic);
    const float note = std::round(side * kNote);
    p.icon(Icon::Music, tile.centered(note, note), theme::music);
    p.text(title_, {bounds_.x + kSide, tile.bottom() + kGap, bounds_.w - 2 * kSide, kLine}, TextStyle::Large, theme::text, Align::Center);
}

bool VideoView::onMouseDown(const MouseEvent& e) {
    if (e.left && e.clicks == 2 && onDoubleClick) onDoubleClick();
    return true;
}

void VideoView::onMouseUp(const MouseEvent& e) { if (e.right && onMenu) onMenu(e.pos); }

bool VideoView::onWheel(const MouseEvent& e) {
    const float change = wheelRest_ + e.wheel * kVolumeStep;
    const float whole = std::trunc(change);
    wheelRest_ = change - whole;
    if (whole != 0) app_.changeVolume(static_cast<int>(whole));
    return true;
}

}  // namespace atom
