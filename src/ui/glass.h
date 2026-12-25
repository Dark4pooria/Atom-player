// Floating glass: when Windows allows a blur, and what the glass looks like. DIPs.
#pragma once
#include <optional>
#include "ui/gfx.h"

namespace ui {

struct GlassConditions { bool transparency = true, highContrast = false, energySaver = false, remote = false, blurWorks = true; };
constexpr bool glassAllowed(const GlassConditions& c) { return c.transparency && !c.highContrast && !c.energySaver && !c.remote && c.blurWorks; }
GlassConditions glassConditions();                // read again when Windows says that something changed, never on a timer
// Tests and ATOM_TEST: true or false whatever Windows says, nothing = as Windows says. Works at once in every window.
void forceGlass(std::optional<bool>);

namespace glass {
inline constexpr Color tint = rgb(0x26272B, .54f), solid = rgb(0x26272B), edge = rgb(0xFFFFFF, .12f);
inline constexpr float dim = .64f;                // so much of the blurred picture is left below the tint: words stay readable over white
inline constexpr float blur = 18, radius = 12;    // blur: standard deviation
inline constexpr float barShadow = 32, menuShadow = 24, panelShadow = 32, shadowOpacity = .6f;   // the shadow reaches so far around the box
}  // namespace glass

}  // namespace ui
