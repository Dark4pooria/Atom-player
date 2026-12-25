// Floating panel on glass: title line with a close button at the right, draggable by it, fades in.
#pragma once
#include "ui/window.h"

namespace ui {

class Panel : public Window {
public:
    bool createPanel(HWND owner, std::wstring title, Size content /*DIPs*/);
    void show();                 // first time: beside the owner, on the same monitor; later: where the user left it
    void hide();
    void toggle() { isShown() ? hide() : show(); }
    bool isShown() const { return shown_; }
    std::function<void()> onVisibility;
protected:
    Rect content() const;        // area for widgets, window DIPs
    void onPaint(Painter&, Size) override;
    std::optional<LRESULT> onMessage(UINT, WPARAM, LPARAM) override;
private:
    void place();
    std::wstring title_; Size content_{}; bool shown_ = false, placed_ = false;
};

}  // namespace ui
