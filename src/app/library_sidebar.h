// The grey column at the left: the playlist with its count, the user's folders, and room for the small picture.
#pragma once
#include <functional>
#include "ui/window.h"

namespace atom {

enum class Section { Playlist, Videos, Music, Downloads };
const wchar_t* sectionName(Section);

class LibrarySidebar : public ui::Widget {
public:
    std::function<void(Section)> onSelect;          // also when the section is already open
    std::function<void()> onPreviewClick;
    void select(Section);
    void setCount(size_t);
    void setPreview(bool);                          // a video is loaded
    void setWindowActive(bool);
    ui::Rect previewSlot() const;                   // empty without a video or without room
    void paint(ui::Painter&) override;
    std::wstring tooltipAt(ui::Point) const override;
    HCURSOR cursorAt(ui::Point) const override;
    bool onMouseDown(const ui::MouseEvent&) override;
    void onMouseMove(const ui::MouseEvent&) override;
    void onMouseLeave() override;
private:
    int entryAt(ui::Point) const;
    Section selected_ = Section::Playlist;
    size_t count_ = 0;
    bool preview_ = false, windowActive_ = true;
    int hot_ = -1;
};

}  // namespace atom
