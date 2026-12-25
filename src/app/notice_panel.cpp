#include "app/notice_panel.h"

#include <algorithm>
#include <cmath>

namespace atom {
namespace {

using namespace ui;

constexpr Size kContent{360, 132};
constexpr float kSide = 24, kButtonWidth = 80, kButtonHeight = 28;
constexpr float kTextTop = 4, kTextHeight = 68, kTextLine = 16.2f;

int linesOf(const std::wstring& text, float width) {
    int lines = 1;
    size_t start = 0, end = 0;                    // of the line, up to the last place where it may break
    for (size_t i = 1; i <= text.size(); ++i) {
        if (i < text.size() && text[i] != L' ' && text[i - 1] != L'/') continue;
        if (end > start && measureText(std::wstring_view(text).substr(start, i - start), TextStyle::Body) > width) {
            ++lines;
            start = end + (text[end] == L' ');
        }
        end = i;
    }
    return lines;
}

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
    const int lines = linesOf(text, space.w);
    const float down = lines > 1 ? std::max(0.0f, std::floor((space.h - static_cast<float>(lines) * kTextLine) / 2)) : 0;    // a single line finds the middle by itself
    text_->wrap = lines > 1;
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
