#include "app/notice_panel.h"

#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr Size kContent{360, 128};
constexpr float kSide = 24, kButtonWidth = 80, kButtonHeight = 22;

}  // namespace

bool NoticePanel::createFor(HWND owner) {
    if (!createPanel(owner, L"Atom Player", kContent)) return false;
    const Rect c = content();
    text_ = root().emplace<Label>(L"", TextStyle::Body, theme::text, Align::Center);
    text_->setBounds({c.x + kSide, c.y + 22, c.w - 2 * kSide, 54});
    auto* ok = root().emplace<PushButton>(L"OK");
    ok->isDefault = true;
    ok->setBounds({c.x + std::floor((c.w - kButtonWidth) / 2), c.bottom() - 18 - kButtonHeight, kButtonWidth, kButtonHeight});
    ok->onClick = [this] { hide(); };
    return true;
}

void NoticePanel::say(const std::wstring& text) {
    text_->wrap = measureText(text, TextStyle::Body) > text_->bounds().w;      // a single line stands in the middle of the space
    text_->setText(text);
    show();
}

std::optional<LRESULT> NoticePanel::onMessage(UINT msg, WPARAM w, LPARAM l) {
    if (msg != WM_KEYDOWN || w != VK_RETURN) return Panel::onMessage(msg, w, l);
    hide();
    return 0;
}

}  // namespace atom
