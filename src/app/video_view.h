// What lies behind the picture: black, or a calm screen with a note and the title while only sound plays.
#pragma once
#include "app/app.h"
#include "ui/window.h"

namespace atom {

class VideoView : public ui::Widget {
public:
    explicit VideoView(App& app) : app_(app) {}
    std::function<void(const ui::MouseEvent&)> onDoubleClick, onMenu;
    void refresh();
    void paint(ui::Painter&) override;
    bool onMouseDown(const ui::MouseEvent&) override;
    void onMouseUp(const ui::MouseEvent&) override;
    bool onWheel(const ui::MouseEvent&) override;       // volume, also for the wheel over the picture
private:
    App& app_;
    bool sound_ = false;                                // nothing to see in this file
    std::wstring title_;
    float wheelRest_ = 0;                               // touchpads send fractions of a step
};

}  // namespace atom
