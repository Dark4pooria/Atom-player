// What the library shows where no list can be: the drop area of an empty playlist, and a short notice for empty folders.
#pragma once
#include "ui/widgets.h"

namespace atom {

class DropArea : public ui::Widget {
public:
    explicit DropArea(std::function<void()> openMedia);
    void setActive(bool);                                 // files are being dragged over the window
    void layout() override;
    void paint(ui::Painter&) override;
private:
    ui::PushButton* open_;
    bool active_ = false;
};

class LibraryNotice : public ui::Widget {
public:
    struct Content {
        ui::Icon icon = ui::Icon::Folder;
        std::wstring title, detail;
        bool operator==(const Content&) const = default;
    };
    void set(Content);
    void paint(ui::Painter&) override;
private:
    Content content_;
};

}  // namespace atom
