// The strip at the top: red, yellow and green buttons, the title, and a button when an update waits.
#pragma once
#include "ui/widgets.h"

namespace atom {

class TitleBar : public ui::Widget {
public:
    enum class Button { None, Close, Minimize, Zoom };
    std::function<void(Button)> onButton;
    std::function<void()> onUpdate;

    TitleBar();
    void setTitle(std::wstring);
    void setActive(bool);                                   // of the window; grey buttons if not
    void setUpdate(std::wstring text, std::wstring tooltip); // empty: no button
    bool isDragArea(ui::Point) const;
    bool isZoomButton(ui::Point) const;
    // Windows treats the green button as part of the frame, so that it can offer its snap layouts there. The window passes on
    // what the pointer does to it.
    void zoomHover(bool);
    void zoomPress(bool down);                              // up while still hovered: a click

    void layout() override;
    void paint(ui::Painter&) override;
    bool onMouseDown(const ui::MouseEvent&) override;
    void onMouseMove(const ui::MouseEvent&) override;
    void onMouseUp(const ui::MouseEvent&) override;
    void onMouseLeave() override;
    void onCaptureLost() override;
private:
    Button buttonAt(ui::Point) const;
    void setHot(bool overButtons, Button down);
    std::wstring title_;
    ui::PushButton* update_;
    bool active_ = true, overButtons_ = false, zoomHovered_ = false;
    Button down_ = Button::None;
};

}  // namespace atom
