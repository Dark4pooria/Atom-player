// Transport controls: one line at the foot of the playlist view (its ground belongs to LibraryView, its place is footerSlot()), or two lines that
// float on glass over the video.
#pragma once
#include "app/app.h"
#include "app/commands.h"
#include "app/places.h"
#include "ui/layer.h"

namespace atom {

class ControlBar : public ui::Widget {
public:
    ControlBar(App&, CommandHost&, bool hud);           // hud: the floating form
    // Called from the owner's App subscription, and with 0 when an effects panel has opened or closed.
    void refresh(uint32_t changes, bool libraryShown, bool fullscreen);
    void keepWayToVideo(bool);                          // the line form: nothing else that can be seen leads there, so that button leaves last
    bool interacting() const;                           // a drag is going on: a floating bar must not fade
    void places(const PlaceSink&) const;                // of the parts that have room, also while the glass below them is hidden
    std::wstring tooltipAt(ui::Point) const override;   // of the part at this point
    void layout() override;
    bool onMouseDown(const ui::MouseEvent&) override;   // on the bare glass: not for the film below
    bool onWheel(const ui::MouseEvent&) override;       // volume, anywhere on the bar
private:
    struct Impl; std::unique_ptr<Impl> impl_;
public:
    ~ControlBar() override;
};

// The floating form with its glass, theme::glassBar high.
class GlassBar : public ui::Layer {
public:
    GlassBar(App& app, CommandHost& host) : controls_(emplace<ControlBar>(app, host, true)) {}
    ControlBar& controls() const { return *controls_; }
    void layout() override { controls_->setBounds(bounds_); }
private:
    ControlBar* controls_;
};

}  // namespace atom
