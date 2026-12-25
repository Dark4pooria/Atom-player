// What the setup window needs beyond the shared controls.
#pragma once
#include <d2d1_3.h>
#include <wrl/client.h>
#include "ui/widgets.h"

namespace atom::setup {

// Leaves out the middle of a path that is too long: C:\...\Programs\Atom Player. If that is not enough, also the end of a long last name.
std::wstring shortPath(const std::wstring& path, float width);

// The room for a wrapped text: as high as it gets at this width, and no wider than its number of lines needs, so that the last line does
// not hold a single word.
ui::Size wrappedSize(std::wstring_view text, float width);

// A text on show and the room it has. What is painted comes from here, so a test can measure whether it fits.
struct Words { std::wstring text; ui::TextStyle style; ui::Rect box; bool wrap = false; };
Words buttonWords(const ui::PushButton&);

// The box, 22 beside it, and the text.
float checkboxWidth(const ui::Checkbox&);
Words checkboxWords(const ui::Checkbox&);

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
    Words words() const;
private:
    std::wstring path_;
};

// One small line, with a warning sign if it is a problem.
class Note : public ui::Widget {
public:
    void set(std::wstring text, bool problem);
    void paint(ui::Painter&) override;
    bool hitTest(ui::Point) const override { return false; }
    Words words() const;
private:
    std::wstring text_;
    bool problem_ = false;
};

// Drawn around the control that has the keyboard.
class FocusRing : public ui::Widget {
public:
    static constexpr float kReach = 4;                     // 2 wide, 2 away from the control
    void paint(ui::Painter&) override;
    bool hitTest(ui::Point) const override { return false; }
};

}  // namespace atom::setup
