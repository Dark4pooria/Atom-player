// Where the parts of the playlist view lie. DIPs from its upper left corner.
#pragma once
#include "ui/gfx.h"

namespace atom {

struct LibraryLayout {
    ui::Rect sidebar, sheet, toolbar, titleBlock, list, footer;      // the last four lie on the sheet, one below the other
    ui::Rect captions;                                               // of the window's buttons; into the corner of the screen when maximised
    bool narrow = false;                                             // the sidebar shows icons only
};
LibraryLayout libraryLayout(ui::Size, bool maximized);

}  // namespace atom
