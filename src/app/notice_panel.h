// A sentence for the user that has no place on a picture: the answer to "Check for updates", or that the engine is broken.
#pragma once
#include "ui/panel.h"
#include "ui/widgets.h"

namespace atom {

class NoticePanel : public ui::Panel {
public:
    bool createFor(HWND owner);
    void say(const std::wstring& text);
protected:
    std::optional<LRESULT> onMessage(UINT, WPARAM, LPARAM) override;
private:
    ui::Label* text_ = nullptr;
};

}  // namespace atom
