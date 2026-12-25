// Where things are, for tests and the log: every bar and view names its parts. Nobody has to know a number of the look.
// Names: open folder subtitles menu search update minimize maximize close title nav0..3 card picture pathback list row0
// repeat0..2 previous back play forward next stop ab time track left speaker volume percent sliders switch full sign menu0..6
#pragma once
#include <functional>
#include <string_view>
#include "ui/gfx.h"

namespace atom {

using PlaceSink = std::function<void(std::string_view name, ui::Rect)>;     // DIPs of the window. What is not on show is not named.

}  // namespace atom
