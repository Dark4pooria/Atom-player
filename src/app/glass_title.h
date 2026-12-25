// The title over the video: name of the file, update, menu, way back to the playlist and the buttons of the window. Floats on glass.
#pragma once
#include "app/places.h"
#include "ui/layer.h"
#include "ui/widgets.h"

namespace atom {

class GlassTitle : public ui::Layer {
public:
    std::function<void()> onUpdate, onPlaylist;
    std::function<void(RECT beside)> onMenu;                // px of the screen
    std::function<bool(const ui::MouseEvent&)> onScroll;    // the wheel, anywhere on it

    GlassTitle();
    void setTitle(std::wstring);
    void setUpdate(std::wstring text, std::wstring tooltip);    // empty: none. In a narrow window a blue point on the menu button stands for it
    void setActive(bool);                                   // of the window; quieter if not
    void setMaximized(bool);                                // close then also takes the room up to the corner of the screen
    bool isDragArea(ui::Point) const;                       // moves the window
    ui::CaptionButtons& captions() const { return *captions_; }
    void places(const PlaceSink&) const;
    std::wstring tooltipAt(ui::Point) const override;       // of the part at this point

    void layout() override;
    void paint(ui::Painter&) override;
    bool hitTest(ui::Point) const override;
    bool onWheel(const ui::MouseEvent& e) override { return onScroll && onScroll(e); }
private:
    class WordButton;
    class MenuButton;
    std::wstring title_, updateText_;
    ui::Rect name_{};
    WordButton* update_;
    MenuButton* menu_;
    ui::IconButton* playlist_;
    ui::CaptionButtons* captions_;
    bool active_ = true, maximized_ = false;
};

}  // namespace atom
