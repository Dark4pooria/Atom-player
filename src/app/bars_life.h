// The life of the bars over the video: they come with the mouse and leave when it rests, and the pointer with them. The same in the
// window and in full screen.
#pragma once
#include <windows.h>
#include <functional>

namespace atom {

class BarsLife {
public:
    static constexpr UINT kRestMs = 2500;
    static constexpr int kComeMs = 140, kGoMs = 260;
    static constexpr UINT kSeenMs = 150;
    static constexpr UINT_PTR kTimer = 2;           // of the window

    struct Stay {                                   // as long as one of these is true, the bars stay
        bool paused = false, atEnd = false, sound = false, pointerOnBar = false, pointerOnPanel = false, menu = false, menuRow = false,
             dragging = false, filesOver = false;
        bool any() const { return paused || atEnd || sound || pointerOnBar || pointerOnPanel || menu || menuRow || dragging || filesOver; }
    };
    std::function<Stay()> stay;
    std::function<void(bool come, int ms)> onBars;
    std::function<void()> onPointer;                // hidden or back

    explicit BarsLife(bool bare) : bare_(bare) {}   // bare: the bars never come, all else is the same
    void attach(HWND window) { hwnd_ = window; }
    void begin();                                   // the video comes on show: the bars are there at once, for a moment
    void end();
    void pointerAt(POINT screen);                   // a mouse message; tells by itself whether the pointer has moved
    void pointerLeft();                             // the window
    void check();                                   // something in Stay may have changed. Only pointerOnPanel ends without a word
    void onTimer();

    bool shown() const { return awake_ && !bare_; }
    bool resting() const { return !awake_; }
    bool justCame() const { return awake_ && GetTickCount64() - came_ < kSeenMs; }     // nobody can have seen them yet
    bool pointerInside() const { return inside_; }
    POINT pointer() const { return pointer_; }
private:
    void wake(int ms);
    void await();
    const bool bare_;
    HWND hwnd_ = nullptr;
    bool on_ = false, awake_ = false, waiting_ = false, kept_ = false, inside_ = false;     // waiting: the timer runs
    POINT pointer_{};
    ULONGLONG came_ = 0;                            // out of the rest
    ULONGLONG since_ = 0;                           // the last move, or the end of what kept the bars
};

}  // namespace atom
