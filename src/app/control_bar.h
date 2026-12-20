// Transport controls. The same widget serves the main window and the full-screen HUD.
#pragma once
#include "app/app.h"
#include "app/commands.h"
#include "ui/widgets.h"

namespace atom {
class ControlBar : public ui::Widget {
public:
    ControlBar(App&, CommandHost&, bool hud);
    void refresh(uint32_t changes, bool libraryShown, bool fullscreen);   // called from the owner's App subscription
    bool interacting() const;                 // a drag is going on: the HUD must not fade
    void layout() override;  void paint(ui::Painter&) override;  bool onWheel(const ui::MouseEvent&) override;
private:
    struct Impl; std::unique_ptr<Impl> impl_;
public:
    ~ControlBar() override;
};
}  // namespace atom
