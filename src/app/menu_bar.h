// File, Playback, Audio, ... under the title bar. Opens dark popup menus and walks along them.
#pragma once
#include "app/commands.h"
#include "ui/window.h"

namespace atom {

class MenuBar : public ui::Widget {
public:
    std::function<std::vector<MenuGroup>()> groups;         // asked anew for every menu, so that it shows the present state
    std::function<void(Cmd)> onCommand;
    std::function<void()> onClosed;                         // after the command, if any

    void setTitles(const std::vector<MenuGroup>&);
    void focus(bool);                                       // Alt: the first menu lights up and waits for Down or Enter
    bool focused() const { return focused_; }
    void open(size_t index);                                // modal
    std::optional<size_t> byLetter(wchar_t) const;

    void paint(ui::Painter&) override;
    bool onMouseDown(const ui::MouseEvent&) override;
    void onMouseMove(const ui::MouseEvent&) override;
    void onMouseLeave() override;
private:
    static constexpr size_t npos = static_cast<size_t>(-1);
    struct Item { std::wstring title; float x, width; };
    ui::Rect itemRect(size_t) const;
    size_t itemAt(ui::Point) const;
    void light(size_t& which, size_t index);
    std::vector<Item> items_;
    size_t hot_ = npos, open_ = npos;
    bool focused_ = false;
};

}  // namespace atom
