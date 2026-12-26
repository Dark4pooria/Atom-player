#include "app/bars_life.h"

#include <utility>

namespace atom {

void BarsLife::begin() {
    if (on_) return;
    on_ = true;
    GetCursorPos(&pointer_);
    since_ = GetTickCount64();
    wake(0);
    check();
}

void BarsLife::end() {
    if (!std::exchange(on_, false)) return;
    KillTimer(hwnd_, kTimer);
    waiting_ = kept_ = false;
    const bool rested = !std::exchange(awake_, false);
    if (!bare_) onBars(false, 0);
    if (rested) onPointer();
}

void BarsLife::wake(int ms) {
    if (std::exchange(awake_, true)) return;
    came_ = ms ? GetTickCount64() : 0;
    if (!bare_) onBars(true, ms);
    onPointer();
}

void BarsLife::await() {
    if (std::exchange(waiting_, true)) return;
    SetTimer(hwnd_, kTimer, kRestMs, nullptr);
}

// Windows also reports the pointer when something below it changes.
void BarsLife::pointerAt(POINT screen) {
    inside_ = true;
    if (!on_ || (screen.x == pointer_.x && screen.y == pointer_.y)) return;
    pointer_ = screen;
    since_ = GetTickCount64();
    wake(kComeMs);
    kept_ ? check() : await();                      // it may have gone from a bar back to the film
}

void BarsLife::pointerLeft() {
    inside_ = false;
    check();
}

void BarsLife::check() {
    if (!on_) return;
    const Stay now = stay();
    if (now.any()) wake(kComeMs);
    if (now.any() || kept_) since_ = GetTickCount64();
    kept_ = now.any();
    if (awake_ && (!kept_ || now.pointerOnPanel)) await();
}

// One timer per rest, however much the mouse moves: it looks back instead of being set again with every move.
void BarsLife::onTimer() {
    KillTimer(hwnd_, kTimer);
    waiting_ = false;
    if (!on_ || !awake_) return;
    const Stay now = stay();
    if (kept_ || now.any()) since_ = GetTickCount64();
    kept_ = now.any();
    if (kept_) {
        if (now.pointerOnPanel) await();
        return;
    }
    if (const ULONGLONG rested = GetTickCount64() - since_; rested + USER_TIMER_MINIMUM < kRestMs) {
        waiting_ = true;
        SetTimer(hwnd_, kTimer, static_cast<UINT>(kRestMs - rested), nullptr);
        return;
    }
    awake_ = false;
    if (!bare_) onBars(false, kGoMs);
    onPointer();
}

}  // namespace atom
