// The glass column at the left: the program's sign, the playlist with its count, the user's folders, and a card with what runs.
// Too narrow for words it shows icons only. Its bounds reach from the edge of the window to the sheet; the glass lies within them.
#pragma once
#include <functional>
#include "app/places.h"
#include "ui/window.h"

namespace atom {

enum class Section { Playlist, Videos, Music, Downloads };
const wchar_t* sectionName(Section);

class LibrarySidebar : public ui::Widget {
public:
    enum class Running { Nothing, Sound, Video };
    std::function<void(Section)> onSelect;          // also when the section is already open
    std::function<void()> onCardClick;
    std::function<void(ui::Point)> onCardMenu;
    std::function<void(int percent)> onCardWheel;   // the volume changes by this
    void select(Section);
    void setCount(size_t);
    void setRunning(Running, std::wstring name);
    void setWindowActive(bool);
    ui::Rect previewSlot() const;                   // of the running picture. Empty without one or without room
    bool isHead(ui::Point) const;                   // beside and below the program's sign, down to the first entry
    void places(const PlaceSink&) const;
    void paint(ui::Painter&) override;
    std::wstring tooltipAt(ui::Point) const override;
    HCURSOR cursorAt(ui::Point) const override;
    bool onMouseDown(const ui::MouseEvent&) override;
    void onMouseUp(const ui::MouseEvent&) override;
    void onMouseMove(const ui::MouseEvent&) override;
    void onMouseLeave() override;
    bool onWheel(const ui::MouseEvent&) override;
private:
    static constexpr int kNothing = -1, kCard = 100;
    ui::Rect glass() const;
    bool narrow() const;
    ui::Rect entryBounds(int) const;
    ui::Rect card() const;                          // empty: nothing runs, or no room
    int partAt(ui::Point) const;                    // an entry, kCard or kNothing
    void paintEntry(ui::Painter&, int) const;
    void paintCard(ui::Painter&) const;
    void setHot(int);
    Section selected_ = Section::Playlist;
    size_t count_ = 0;
    Running running_ = Running::Nothing;
    std::wstring name_;
    bool windowActive_ = true;
    int hot_ = kNothing;
    float wheelRest_ = 0;
};

}  // namespace atom
