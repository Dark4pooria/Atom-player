#include "app/video_view.h"

#include <algorithm>
#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr float kVolumeStep = 5, kNote = 112, kGap = 22, kLine = 28;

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
    if (!sound_) return p.fill(bounds_, rgb(0x000000));
    p.gradient(bounds_, 0, rgb(0x1F1F1F), rgb(0x101010));
    const float note = std::floor(std::min(kNote, bounds_.h * 0.4f)), top = std::floor(bounds_.y + (bounds_.h - note - kGap - kLine) / 2);
    p.icon(Icon::Music, {bounds_.x + std::floor((bounds_.w - note) / 2), top, note, note}, rgb(0x5C5C5C));
    p.text(title_, {bounds_.x + 24, top + note + kGap, bounds_.w - 48, kLine}, TextStyle::Large, theme::textSecondary, Align::Center);
}

bool VideoView::onMouseDown(const MouseEvent& e) {
    if (e.left && e.clicks == 2 && onDoubleClick) onDoubleClick(e);
    return true;
}

void VideoView::onMouseUp(const MouseEvent& e) { if (e.right && onMenu) onMenu(e); }

bool VideoView::onWheel(const MouseEvent& e) {
    const float change = wheelRest_ + e.wheel * kVolumeStep;
    const float whole = std::trunc(change);
    wheelRest_ = change - whole;
    if (whole != 0) app_.changeVolume(static_cast<int>(whole));
    return true;
}

}  // namespace atom
