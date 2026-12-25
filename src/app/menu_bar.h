// File, Playback, Audio, ... on glass below the title, while Alt asks for them. Opens popup menus and walks along them.
#pragma once
#include "app/commands.h"
#include "app/places.h"
#include "ui/layer.h"

namespace atom {

class MenuBar : public ui::Layer {
public:
    static constexpr float kHeight = 36;
    std::function<std::vector<MenuGroup>()> groups;         // asked anew for every menu, so that it shows the present state
    std::function<void(Cmd)> onCommand;
    std::function<void()> onClosed;                         // after the command, if any
    std::function<bool(const ui::MouseEvent&)> onScroll;    // the wheel, anywhere on it

    void setTitles(const std::vector<MenuGroup>&);
    void focus(bool);                                       // Alt: the first menu lights up and waits for Down or Enter
    bool focused() const { return focused_; }
    void open(size_t index);                                // modal
    std::optional<size_t> byLetter(wchar_t) const;
    void places(const PlaceSink&) const;                    // menu0, menu1, ...

    void setBounds(ui::Rect) override;                      // takes no more of the width than it needs
    void paint(ui::Painter&) override;
    bool onMouseDown(const ui::MouseEvent&) override;
    void onMouseMove(const ui::MouseEvent&) override;
    void onMouseLeave() override;
    bool onWheel(const ui::MouseEvent& e) override { return onScroll && onScroll(e); }
private:
    static constexpr size_t npos = static_cast<size_t>(-1);
    struct Item { std::wstring title; float x, width; };
    ui::Rect itemRect(size_t) const;
    size_t itemAt(ui::Point) const;
    void light(size_t& which, size_t index);
    std::vector<Item> items_;
    float width_ = 0;
    size_t hot_ = npos, open_ = npos;
    bool focused_ = false;
};

}  // namespace atom
