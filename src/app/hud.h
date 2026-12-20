// The floating controls of the full screen: they come with the mouse and fade away when it rests, and the pointer with them.
#pragma once
#include "app/control_bar.h"

namespace atom {

class Hud : public ui::Window {
public:
    Hud(App&, CommandHost&);
    std::function<void()> onPointer;                // it has to be shown or hidden

    bool createFor(HWND owner);
    void begin();                                   // full screen starts: nothing to see until the mouse moves
    void end();
    void pointerAt(POINT screen);                   // a mouse message over the full screen; tells by itself whether it moved
    void show();
    bool pointerHidden() const { return !awake_; }
    void refresh(uint32_t changes);
protected:
    void onLayout(ui::Size) override;
    void onPaint(ui::Painter&, ui::Size) override;
    std::optional<LRESULT> onMessage(UINT, WPARAM, LPARAM) override;
private:
    void fadeOut();
    void place();
    void restCheck();
    void wakePointer(bool);
    ControlBar* bar_;
    bool shown_ = false, awake_ = true, pointerOn_ = false;
    POINT pointer_{};
    ULONGLONG lastMove_ = 0;
};

}  // namespace atom
