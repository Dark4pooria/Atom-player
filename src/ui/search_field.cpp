#include "ui/controls.h"
#include <imm.h>

namespace ui {
namespace {

constexpr float kLeft = 9, kIcon = 14, kGap = 7, kRight = 7, kClear = 16, kKeyPadding = 4, kKeyHeight = 17;
constexpr size_t kLongest = 256;                 // every repaint measures the whole text
constexpr wchar_t kPlaceholder[] = L"Search";

std::wstring clipboardLine(HWND owner) {
    std::wstring line;
    if (!OpenClipboard(owner)) return line;
    if (const HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* text = static_cast<const wchar_t*>(GlobalLock(data))) {
            const size_t capacity = std::min(GlobalSize(data) / sizeof(wchar_t), kLongest);
            for (size_t i = 0; i < capacity && text[i] >= L' '; ++i) line += text[i];
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return line;
}

}  // namespace

Rect SearchField::clearBounds() const { return {bounds_.right() - kClear - kRight + 1, bounds_.y + (bounds_.h - kClear) / 2, kClear, kClear}; }

void SearchField::setText(std::wstring t) {
    if (t == text_) return;
    text_ = std::move(t);
    caret_ = true;
    invalidate();
}

void SearchField::edit(std::wstring t) {
    if (t.size() > kLongest) t.resize(kLongest);
    if (t == text_) return;
    setText(std::move(t));
    if (onChange) onChange(text_);
}

void SearchField::setFocused(bool focused) {
    if (focused == focused_) return;
    focused_ = focused;
    caret_ = true;
    const UINT blink = GetCaretBlinkTime();       // INFINITE when the user switched blinking off
    if (!focused) stopTimer();
    else if (blink && blink != INFINITE) startTimer(static_cast<int>(blink));
    if (window() && window()->hwnd()) ImmAssociateContextEx(window()->hwnd(), nullptr, focused ? IACE_DEFAULT : 0);
    invalidate();
}

void SearchField::onTimer() {
    caret_ = !caret_;
    invalidate();
}

bool SearchField::onChar(wchar_t c) {
    if (!focused_ || c < L' ' || c == 0x7F) return false;
    edit(text_ + c);
    return true;
}

bool SearchField::onKey(WPARAM vk, bool ctrl) {
    if (!focused_) return false;
    if (vk == VK_ESCAPE && !text_.empty()) {
        edit({});
        return true;
    }
    if (vk == VK_BACK) {
        std::wstring t = ctrl ? std::wstring() : text_;
        if (!t.empty()) {
            const bool pair = t.size() > 1 && IS_LOW_SURROGATE(t.back()) && IS_HIGH_SURROGATE(t[t.size() - 2]);
            t.resize(t.size() - (pair ? 2 : 1));
        }
        edit(std::move(t));
        return true;
    }
    if (vk == 'V' && ctrl) {
        edit(text_ + clipboardLine(window() ? window()->hwnd() : nullptr));
        return true;
    }
    return false;
}

void SearchField::paint(Painter& p) {
    constexpr float radius = 9;
    p.fillRounded(bounds_, radius, theme::field);
    p.strokeRounded(bounds_, radius, focused_ ? theme::focusRing : theme::fieldEdge);
    p.icon(Icon::Search, {bounds_.x + kLeft, bounds_.y + (bounds_.h - kIcon) / 2, kIcon, kIcon}, theme::fieldHint);

    const float left = bounds_.x + kLeft + kIcon + kGap;
    float right = bounds_.right() - kRight;
    if (!text_.empty()) {
        const Rect clear = clearBounds();
        right = clear.x - 3;
        p.icon(Icon::Close, clear.centered(12, 12), theme::textSecondary);
    } else if (!shortcut.empty()) {
        const float w = std::ceil(measureText(shortcut, TextStyle::Small)) + 2 * kKeyPadding + 2;
        const Rect key{right - w, bounds_.y + (bounds_.h - kKeyHeight) / 2, w, kKeyHeight};
        if (key.x > left + measureText(kPlaceholder, TextStyle::Body) + kGap) {
            p.strokeRounded(key, 5, theme::keycapEdge);
            p.text(shortcut, key, TextStyle::Small, theme::fieldHint, Align::Center);
            right = key.x - 3;
        }
    }
    const Rect area{left, bounds_.y, right - left, bounds_.h};
    if (text_.empty()) p.text(kPlaceholder, {area.x + (focused_ ? 2 : 0), area.y, area.w, area.h}, TextStyle::Body, theme::fieldHint);

    const float width = measureText(text_, TextStyle::Body);
    const float start = std::min(area.x, area.right() - width - 2);             // long text: the end stays in view
    p.pushClip(area);
    p.text(text_, {start, area.y, width + 1, area.h}, TextStyle::Body, theme::text);
    if (focused_ && caret_) p.line({start + width + 1, area.y + area.h / 2 - 7}, {start + width + 1, area.y + area.h / 2 + 7}, theme::text);
    p.popClip();
}

bool SearchField::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    if (!text_.empty() && clearBounds().contains(e.pos)) edit({});
    setFocused(true);
    return true;
}

HCURSOR SearchField::cursorAt(Point p) const {
    return !text_.empty() && clearBounds().contains(p) ? nullptr : LoadCursorW(nullptr, IDC_IBEAM);
}

}  // namespace ui
