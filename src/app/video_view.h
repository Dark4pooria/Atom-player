// The whole window while a video is on show. Takes the mouse over the picture. Paints only what no picture covers: a calm screen with
// a note and the title while only sound plays.
#pragma once
#include "app/app.h"
#include "ui/window.h"

namespace atom {

class VideoView : public ui::Widget {
public:
    explicit VideoView(App& app) : app_(app) {}
    std::function<void()> onDoubleClick;
    std::function<void(ui::Point)> onMenu;              // right click
    void refresh();
    bool sound() const { return sound_; }               // nothing to see in this file
    void paint(ui::Painter&) override;
    bool onMouseDown(const ui::MouseEvent&) override;
    void onMouseUp(const ui::MouseEvent&) override;
    bool onWheel(const ui::MouseEvent&) override;       // volume
private:
    App& app_;
    bool sound_ = false;
    std::wstring title_;
    float wheelRest_ = 0;                               // touchpads send fractions of a step
};

}  // namespace atom
