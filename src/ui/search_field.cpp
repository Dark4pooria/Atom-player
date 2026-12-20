#include "ui/controls.h"
#include <imm.h>

namespace ui {
namespace {

constexpr float kIcon = 12, kTextLeft = 23, kClear = 14;
constexpr size_t kLongest = 256;                 // every repaint measures the whole text
constexpr wchar_t kPlaceholder[] = L"Search";

Rect clearButton(Rect bounds) { return {bounds.right() - kClear - 4, bounds.y + (bounds.h - kClear) / 2, kClear, kClear}; }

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
    constexpr float radius = 5;
    p.fillRounded(bounds_, radius, theme::field);
    p.strokeRounded(bounds_, radius, focused_ ? theme::focusRing : theme::fieldEdge);

    const bool resting = text_.empty() && !focused_;                            // icon and hint in the middle, as on macOS
    const float hint = measureText(kPlaceholder, TextStyle::Body);
    const float left = resting ? bounds_.x + (bounds_.w - hint - kIcon - 5) / 2 : bounds_.x + 7;
    p.icon(Icon::Search, {left, bounds_.y + (bounds_.h - kIcon) / 2, kIcon, kIcon}, theme::textSecondary);
    const float x = resting ? left + kIcon + 5 : bounds_.x + kTextLeft;
    const Rect area{x, bounds_.y, bounds_.right() - x - (text_.empty() ? 4 : kClear + 7), bounds_.h};
    if (text_.empty()) p.text(kPlaceholder, {area.x + (resting ? 0 : 2), area.y, hint + 2, area.h}, TextStyle::Body, theme::textQuiet);

    const float width = measureText(text_, TextStyle::Body);
    const float start = std::min(area.x, area.right() - width - 2);             // long text: the end stays in view
    p.pushClip(area);
    p.text(text_, {start, area.y, width + 1, area.h}, TextStyle::Body, theme::text);
    if (focused_ && caret_) p.line({start + width + 1, area.y + area.h / 2 - 7}, {start + width + 1, area.y + area.h / 2 + 7}, theme::text);
    p.popClip();

    if (!text_.empty()) {
        const Rect clear = clearButton(bounds_);
        p.circle({clear.x + clear.w / 2, clear.y + clear.h / 2}, 6, theme::pill);
        p.icon(Icon::Close, clear.centered(9, 9), theme::field);
    }
}

bool SearchField::onMouseDown(const MouseEvent& e) {
    if (!e.left) return false;
    if (!text_.empty() && clearButton(bounds_).contains(e.pos)) edit({});
    setFocused(true);
    return true;
}

HCURSOR SearchField::cursorAt(Point p) const {
    return !text_.empty() && clearButton(bounds_).contains(p) ? nullptr : LoadCursorW(nullptr, IDC_IBEAM);
}

}  // namespace ui
