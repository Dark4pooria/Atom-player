// Sidebar, header with search, list and drop area, as in docs/reference/vlc-mac-library-layout.png, in dark colours.
#pragma once
#include "app/app.h"
#include "app/commands.h"
#include "ui/widgets.h"

namespace atom {
class LibraryView : public ui::Widget {
public:
    LibraryView(App&, CommandHost&);
    ~LibraryView() override;
    void refresh(uint32_t changes);
    void focusSearch();
    bool typing() const;                                    // the search field has the focus
    void stopTyping();                                      // before the view is hidden
    bool onChar(wchar_t);                                   // true if the search field took it
    bool onKey(WPARAM vk, bool ctrl, bool shift);           // list and search keys; never Left/Right
    ui::Rect previewSlot() const;                           // where the main window puts the small picture; empty if none
    std::function<void()> onPreviewClick;                   // back to the video view
    // Files dragged over or dropped (window DIPs). Returns the playlist insert position.
    void dragOver(std::optional<ui::Point>);
    size_t dropIndex(ui::Point) const;
    void setWindowActive(bool);
    void layout() override;  void paint(ui::Painter&) override;  void paintOver(ui::Painter&) override;  void onTimer() override;
private:
    struct Impl; std::unique_ptr<Impl> impl_;
};
}  // namespace atom
