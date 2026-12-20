// The section's name in the library's header. Inside subfolders: a back button and the way there, each step clickable.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "ui/window.h"

namespace atom {
class PathBar : public ui::Widget {
public:
    std::function<void(size_t depth)> onOpen;             // 0 = the section itself
    void setPath(std::vector<std::wstring> names);        // section, subfolder, its subfolder...
    void layout() override;
    void paint(ui::Painter&) override;
    std::wstring tooltipAt(ui::Point) const override;
    bool onMouseDown(const ui::MouseEvent&) override;
    void onMouseMove(const ui::MouseEvent&) override;
    void onMouseUp(const ui::MouseEvent&) override;
    void onMouseLeave() override;
    void onCaptureLost() override;
private:
    struct Step { ui::Rect box; size_t depth = 0; };      // the first one is the back button
    int stepAt(ui::Point) const;
    void setHot(int);
    std::vector<std::wstring> names_;
    std::vector<Step> steps_;
    int hot_ = -1, down_ = -1;
};
}  // namespace atom
