// What the setup window needs beyond the shared controls.
#pragma once
#include <d2d1_3.h>
#include <wrl/client.h>
#include "ui/widgets.h"

namespace atom::setup {

// Leaves out the middle of a path that is too long: C:\...\Programs\Atom Player.
std::wstring shortPath(const std::wstring& path, float width);

// Close and minimise at the left of the title bar. The third button is grey: this window has one size.
class TitleButtons : public ui::Widget {
public:
    static constexpr float kWidth = 66;
    std::function<void()> onClose, onMinimize;
    void setActive(bool);                                  // grey while another window is in front
    void paint(ui::Painter&) override;
    bool onMouseDown(const ui::MouseEvent&) override;
    void onMouseMove(const ui::MouseEvent&) override;
    void onMouseUp(const ui::MouseEvent&) override;
    void onMouseEnter() override { invalidate(); }
    void onMouseLeave() override;
    void onCaptureLost() override;
private:
    int buttonAt(ui::Point) const;                         // -1 = none
    bool active_ = true;
    int hot_ = -1, down_ = -1;
};

// The program icon with a soft shadow, sharp at every scale.
class AppIcon : public ui::Widget {
public:
    static constexpr float kShadow = 16;                   // free space around the icon, inside the bounds
    AppIcon();
    void paint(ui::Painter&) override;
    bool hitTest(ui::Point) const override { return false; }
private:
    std::vector<uint32_t> pixels_;                         // premultiplied BGRA
    int side_ = 0;
    Microsoft::WRL::ComPtr<ID2D1Device> device_;           // the one that bitmap_ lives on
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap_;
};

// Moves evenly to each new value; the work itself reports in jumps.
class SmoothProgress : public ui::ProgressBar {
public:
    std::function<void()> onFull;
    void restart();
    void aim(double fraction);
    void onTimer() override;
private:
    double shown_ = 0, target_ = 0;
};

// Shows a folder, shortened if need be; then the tooltip has all of it.
class FolderField : public ui::Widget {
public:
    void setPath(std::wstring);
    void paint(ui::Painter&) override;
    std::wstring tooltipAt(ui::Point) const override;
private:
    std::wstring shown() const;
    std::wstring path_;
};

// One small line, with a warning sign if it is a problem.
class Note : public ui::Widget {
public:
    void set(std::wstring text, bool problem);
    void paint(ui::Painter&) override;
    bool hitTest(ui::Point) const override { return false; }
private:
    std::wstring text_;
    bool problem_ = false;
};

// Drawn around the control that has the keyboard.
class FocusRing : public ui::Widget {
public:
    void paint(ui::Painter&) override;
    bool hitTest(ui::Point) const override { return false; }
};

}  // namespace atom::setup
