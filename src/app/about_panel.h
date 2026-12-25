// "About Atom Player": icon, version, engine, font and licences.
#pragma once
#include "app/commands.h"
#include "ui/panel.h"

namespace atom {

class AboutPanel : public ui::Panel {
public:
    bool createFor(HWND owner, std::function<void(Cmd)> onCommand);
protected:
    void onPaint(ui::Painter&, ui::Size) override;
};

}  // namespace atom
