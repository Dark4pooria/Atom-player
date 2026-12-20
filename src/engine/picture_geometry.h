// Mirror, crop and aspect are set as seen on screen, but the engine applies them before it rotates the picture.
// Pure logic: translates them to the unrotated source. rotation = clockwise, file and user together.
#pragma once
#include <string>
#include "engine/player.h"

namespace atom {

struct Mirror { bool horizontal = false, vertical = false; bool operator==(const Mirror&) const = default; };

int normalRotation(int degrees);                                        // 0, 90, 180 or 270
Mirror sourceMirror(Mirror onScreen, int rotation);
CropSettings sourceCrop(const CropSettings& onScreen, Mirror mirrorOnScreen, int rotation);

// The decoded picture. Files may say that only a part of it is meant to be seen.
struct SourcePicture {
    int x = 0, y = 0, width = 0, height = 0;                            // that part, in pixels
    int displayWidth = 0, displayHeight = 0;                            // its size with the right pixel shape
    int rotation = 0;
};
std::string cropRect(const CropSettings& source, const SourcePicture&);    // "WxH+X+Y" in even pixels, "" = nothing to crop
struct Size { int width = 0, height = 0; };
Size sizeOnScreen(const CropSettings& source, const SourcePicture&);       // after crop and rotation, not scaled to the window
std::string sourceAspect(const std::string& onScreen, int rotation);       // "" -> "no"

}  // namespace atom
