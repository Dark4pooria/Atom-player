#include "app/notice_panel.h"

#include <algorithm>
#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr Size kContent{360, 132};
constexpr float kSide = 24, kButtonWidth = 80, kButtonHeight = 28;
constexpr float kTextTop = 4, kTextHeight = 68;

}  // namespace

bool NoticePanel::createFor(HWND owner) {
    if (!createPanel(owner, L"Atom Player", kContent)) return false;
    const Rect c = content();
    text_ = root().emplace<Label>(L"", TextStyle::Body, theme::text, Align::Center);
    auto* ok = root().emplace<PushButton>(L"OK");
    ok->isDefault = true;
    ok->setBounds({c.x + std::floor((c.w - kButtonWidth) / 2), c.bottom() - 18 - kButtonHeight, kButtonWidth, kButtonHeight});
    ok->onClick = [this] { hide(); };
    return true;
}

void NoticePanel::say(const std::wstring& text) {
    const Rect c = content(), space{c.x + kSide, c.y + kTextTop, c.w - 2 * kSide, kTextHeight};
    const Wrapped words = measureWrapped(text, text_->style, space.w);
    text_->wrap = words.lines > 1;
    const float down = text_->wrap ? std::max(0.0f, std::floor((space.h - words.size.h) / 2)) : 0;    // a single line finds the middle by itself
    text_->setBounds({space.x, space.y + down, space.w, space.h - down});
    text_->setText(text);
    show();
}

std::optional<LRESULT> NoticePanel::onMessage(UINT msg, WPARAM w, LPARAM l) {
    if (msg != WM_KEYDOWN || w != VK_RETURN) return Panel::onMessage(msg, w, l);
    hide();
    return 0;
}

}  // namespace atom
