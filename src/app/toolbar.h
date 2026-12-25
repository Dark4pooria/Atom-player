// The first line of the sheet: open, folder, subtitles and menu at the left; an update, the search and the window's buttons at the right.
#pragma once
#include "app/app.h"
#include "app/commands.h"
#include "app/places.h"
#include "ui/widgets.h"

namespace atom {

class Toolbar : public ui::Widget {
public:
    Toolbar(App&, CommandHost&);
    std::function<void(RECT)> onMenu;                               // the menu button's place on the screen
    void refresh(uint32_t changes);
    void setUpdate(std::wstring text, std::wstring tooltip);        // no text: none
    void setCaptions(ui::Rect);                                     // may reach out of the bounds
    ui::SearchField* search() const { return search_; }
    ui::CaptionButtons* captions() const { return captions_; }
    bool isEmpty(ui::Point) const;                                  // no control there
    void places(const PlaceSink&) const;
    void layout() override;
    void paintOver(ui::Painter&) override;
    bool hitTest(ui::Point) const override;
private:
    void openSubtitles();
    App& app_;
    CommandHost& host_;
    ui::PushButton *open_, *update_;
    ui::IconButton *folder_, *subtitles_, *menu_;
    ui::SearchField* search_;
    ui::CaptionButtons* captions_;
    bool updateOnMenu_ = false;                                     // no room for the button: a point on the menu's
};

}  // namespace atom
