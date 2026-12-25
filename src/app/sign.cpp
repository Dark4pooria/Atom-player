#include "app/sign.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <optional>
#include <utility>

#include "app/menu_bar.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kSkipHeight = 44, kSkipIcon = 22, kSkipPadding = 16, kHeight = 36, kIcon = 16, kPadding = 12, kGap = 8;
constexpr float kForward = 0.61f, kBack = 0.39f, kDown = 0.40f;         // of the picture: middle of a skip across, its upper edge down
constexpr float kAboveFooter = 12;
constexpr float kUnderTitle = 2 * theme::glassInset + theme::glassTitle;
constexpr int kLeaveMs = 160;

// "Volume 30 %": the same loudspeaker as in the bar.
Icon volumeIcon(const std::wstring& text) {
    const long value = std::wcstol(text.c_str() + std::min(text.find_first_of(L"0123456789"), text.size()), nullptr, 10);
    return value == 0 ? Icon::VolumeMute : value < 50 ? Icon::VolumeLow : Icon::VolumeHigh;
}

Icon iconOf(const Message& message) {
    using Kind = Message::Kind;
    switch (message.kind) {
    case Kind::Back: case Kind::Start: return Icon::Back10;
    case Kind::Forward: case Kind::End: return Icon::Forward10;
    case Kind::Volume: return volumeIcon(message.text);
    case Kind::Muted: return Icon::VolumeMute;
    case Kind::Speed: return Icon::Play;
    case Kind::Repeat: case Kind::Loop: return Icon::Repeat;
    case Kind::Track: return message.text.starts_with(L"Audio") ? Icon::Music : Icon::Subtitles;
    case Kind::Picture: return Icon::Film;
    default: return Icon::Warning;
    }
}

float widthOf(std::wstring_view words, TextStyle style) { return std::ceil(measureText(words, style)); }

// "Skipped <name>: it cannot be played": the reason is worth more than the end of the name.
std::wstring shortened(const std::wstring& text, float room, TextStyle style) {
    const size_t reason = text.rfind(L": ");
    if (reason == std::wstring::npos || widthOf(text, style) <= room) return text;
    const auto cut = [&](size_t letters) {
        if (letters > 0 && IS_HIGH_SURROGATE(text[letters - 1])) --letters;
        while (letters > 0 && text[letters - 1] == L' ') --letters;
        return text.substr(0, letters) + L"\u2026" + text.substr(reason);
    };
    size_t fits = 0, tooMany = reason;
    while (tooMany - fits > 1) {
        const size_t half = (fits + tooMany) / 2;
        (widthOf(cut(half), style) <= room ? fits : tooMany) = half;
    }
    return cut(fits);
}

}  // namespace

void Sign::say(const Message& message) {
    if (message.text.empty() || (message.serial && message.serial == message_.serial)) return;     // kAll brings the last one once more
    const bool sameSign = shown() && message.kind == message_.kind;
    message_ = message;
    const TextStyle style = isSkip() ? TextStyle::Page : TextStyle::Medium;
    const float padding = isSkip() ? kSkipPadding : kPadding, words = widthOf(message_.text, style);
    const float detail = message_.detail.empty() ? 0 : kGap + widthOf(message_.detail, TextStyle::TimeSmall);
    const float width = 2 * padding + (isSkip() ? kSkipIcon : kIcon) + kGap + words + detail;
    width_ = isSkip() && sameSign ? std::max(width_, width) : width;    // stands still while quick taps count up

    std::optional<Window::Batch> together;                              // else a sign that is still leaving would flare up with its old words
    if (Window* w = window(); w && w->hwnd() && !shown()) together.emplace(*w);
    setBounds(box());
    invalidate();
    show();
    startTimer(message_.ms);
}

void Sign::place(Rect area, bool overVideo, bool menuRow) {
    area_ = area;
    overVideo_ = overVideo;
    menuRow_ = menuRow;
    setBounds(box());
}

Rect Sign::box() const {
    const float w = std::min(width_, area_.w - 2 * theme::glassInset), h = isSkip() ? kSkipHeight : kHeight;
    const auto around = [&](float middle) { return std::clamp(middle - w / 2, area_.x + theme::glassInset, area_.right() - theme::glassInset - w); };
    if (w <= 0) return {};
    if (!overVideo_) return {around(area_.x + area_.w / 2), area_.bottom() - kAboveFooter - h, w, h};
    if (isSkip()) return {around(area_.x + area_.w * (isBack() ? kBack : kForward)), area_.y + std::floor(area_.h * kDown), w, h};
    return {area_.x + theme::glassInset, area_.y + kUnderTitle + (menuRow_ ? MenuBar::kHeight + theme::glassInset : 0), w, h};
}

void Sign::places(const PlaceSink& say) const {
    if (shown()) say("sign", bounds_);
}

void Sign::paint(Painter& p) {
    Layer::paint(p);
    const bool skip = isSkip();
    const TextStyle style = skip ? TextStyle::Page : TextStyle::Medium;
    const float padding = skip ? kSkipPadding : kPadding, icon = skip ? kSkipIcon : kIcon;
    p.icon(iconOf(message_), {bounds_.x + padding, bounds_.y + (bounds_.h - icon) / 2, icon, icon},
           message_.kind == Message::Kind::Warning ? theme::danger : theme::text);

    float x = bounds_.x + padding + icon + kGap;
    const float end = bounds_.right() - padding;
    const auto write = [&](std::wstring_view words, float width, TextStyle in, Color color) {
        p.text(words, {x, bounds_.y, std::max(0.0f, width) + 1, bounds_.h}, in, color);      // 1: the last letter may lean over
        x += width;
    };
    if (message_.detail.empty()) {
        write(message_.kind == Message::Kind::Warning ? shortened(message_.text, end - x, style) : message_.text, end - x, style, theme::text);
        return;
    }
    write(message_.text, widthOf(message_.text, style), style, theme::text);
    x += kGap;
    write(message_.detail, end - x, TextStyle::TimeSmall, theme::textSecondary);
}

void Sign::onTimer() {
    stopTimer();
    hide(kLeaveMs);
}

}  // namespace atom
