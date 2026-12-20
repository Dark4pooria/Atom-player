#include "engine/picture_geometry.h"

#include <algorithm>
#include <utility>

namespace atom {

namespace {

constexpr double kMaxCrop = 0.45;       // per edge, so that something is always left

bool sideways(int rotation) { return rotation == 90 || rotation == 270; }

int evenPixels(double fraction, int size) { return static_cast<int>(std::clamp(fraction, 0.0, kMaxCrop) * size / 2 + 0.5) * 2; }

}  // namespace

int normalRotation(int degrees) { return (degrees % 360 + 360) % 360 / 90 * 90; }

Mirror sourceMirror(Mirror onScreen, int rotation) {
    return sideways(rotation) ? Mirror{onScreen.vertical, onScreen.horizontal} : onScreen;
}

CropSettings sourceCrop(const CropSettings& onScreen, Mirror mirror, int rotation) {
    CropSettings c = onScreen;
    if (mirror.horizontal) std::swap(c.left, c.right);
    if (mirror.vertical) std::swap(c.top, c.bottom);
    switch (rotation) {                                         // which screen edge each source edge ended up at
    case 90: return {c.top, c.right, c.bottom, c.left};
    case 180: return {c.right, c.bottom, c.left, c.top};
    case 270: return {c.bottom, c.left, c.top, c.right};
    default: return c;
    }
}

std::string cropRect(const CropSettings& source, const SourcePicture& picture) {
    const int left = evenPixels(source.left, picture.width), top = evenPixels(source.top, picture.height);
    const int right = evenPixels(source.right, picture.width), bottom = evenPixels(source.bottom, picture.height);
    const int width = (picture.width - left - right) & ~1, height = (picture.height - top - bottom) & ~1;
    if ((left | top | right | bottom) == 0 || width < 2 || height < 2) return {};
    return std::to_string(width) + "x" + std::to_string(height) + "+" + std::to_string(picture.x + left) + "+" + std::to_string(picture.y + top);
}

Size sizeOnScreen(const CropSettings& source, const SourcePicture& picture) {
    const auto rest = [](int size, double from, double to) {
        return static_cast<int>(size * (1 - std::clamp(from, 0.0, kMaxCrop) - std::clamp(to, 0.0, kMaxCrop)) + 0.5);
    };
    Size size{rest(picture.displayWidth, source.left, source.right), rest(picture.displayHeight, source.top, source.bottom)};
    if (sideways(picture.rotation)) std::swap(size.width, size.height);
    return size;
}

std::string sourceAspect(const std::string& onScreen, int rotation) {
    const size_t colon = onScreen.find(':');
    if (colon == onScreen.npos) return "no";
    return sideways(rotation) ? onScreen.substr(colon + 1) + ":" + onScreen.substr(0, colon) : onScreen;
}

}  // namespace atom
