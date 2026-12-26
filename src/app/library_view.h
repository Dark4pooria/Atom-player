// The playlist view: a glass sidebar, and a sheet with toolbar, title, list and room for the control bar. Covers the whole window.
#pragma once
#include "app/app.h"
#include "app/commands.h"
#include "app/places.h"
#include "ui/widgets.h"

namespace atom {
class LibraryView : public ui::Widget {
public:
    LibraryView(App&, CommandHost&);
    ~LibraryView() override;
    void refresh(uint32_t changes);
    void revealCurrent();                                   // the running file, when the view comes on show
    void focusSearch();
    bool typing() const;                                    // the search field has the focus
    void stopTyping();                                      // before the view is hidden
    bool onChar(wchar_t);                                   // true if the search field took it
    bool onKey(WPARAM vk, bool ctrl, bool shift);           // list and search keys; never Left/Right
    ui::Rect previewSlot() const;                           // where the small picture belongs; empty if none. The view is transparent there
    std::function<void()> onPreviewClick;                   // to the video view
    ui::Rect footerSlot() const;                            // where the control bar belongs, within the edge of the sheet
    ui::CaptionButtons* captions() const;
    bool isDragArea(ui::Point) const;                       // the window is moved there, as by a title bar
    std::function<void(RECT)> onMenu;                       // the whole menu is wanted beside this part of the screen
    void setUpdate(std::wstring text, std::wstring tooltip);        // no text: none
    void setMaximized(bool);
    void places(const PlaceSink&) const;
    // Files dragged over or dropped (window DIPs). Returns the playlist insert position.
    void dragOver(std::optional<ui::Point>);
    size_t dropIndex(ui::Point) const;
    void setWindowActive(bool);
    void layout() override;  void paint(ui::Painter&) override;  void paintOver(ui::Painter&) override;  void onTimer() override;
private:
    struct Impl; std::unique_ptr<Impl> impl_;
};
}  // namespace atom
