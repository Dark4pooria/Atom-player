// Colours and sizes of the whole program. DIPs. Glass has its own in glass.h.
#pragma once
#include <cstdint>

namespace ui {

struct Color { float r = 0, g = 0, b = 0, a = 1; };
constexpr Color rgb(uint32_t hex, float a = 1.0f) {
    return {((hex >> 16) & 255) / 255.0f, ((hex >> 8) & 255) / 255.0f, (hex & 255) / 255.0f, a};
}
constexpr Color withAlpha(Color c, float a) { return {c.r, c.g, c.b, a}; }

namespace theme {
constexpr Color white(float a) { return {1, 1, 1, a}; }
constexpr Color black(float a) { return {0, 0, 0, a}; }

// Ground of a window, with soft glows (drawGlows) that shine through the sidebar.
inline constexpr Color window = rgb(0x19191B), glowRed = rgb(0x7A514B), glowBlue = rgb(0x43577C), glowBrown = rgb(0x40362F);
// The sheet with toolbar, list and footer.
inline constexpr Color sheet = rgb(0x1E1F21), sheetTop = rgb(0x2A2B2C), sheetBottom = rgb(0x292A2B), sheetEdge = white(0.07f);
inline constexpr Color hairline = rgb(0xE4E7EE, 0.08f), hairlineStrong = rgb(0xE4E7EE, 0.10f);
inline constexpr Color sidebarTop = white(0.08f), sidebarBottom = white(0.02f), sidebarEdge = white(0.12f);
inline constexpr Color sidebarText = rgb(0xFBEEE9), sidebarIcon = rgb(0xE6D3CB), sidebarCaption = rgb(0xDCC9C1);
inline constexpr Color card = rgb(0x1C1A1C, 0.50f), cardEdge = white(0.09f);
// What is active, and the main button. On the blue only onAccent: text has less than 4.5:1 there. Hover gets darker for the same reason.
inline constexpr Color accent = rgb(0x1570EE), accentHover = rgb(0x1267DC), accentDown = rgb(0x0F59C0), onAccent = rgb(0xFFFFFF);
inline constexpr Color accentEdge = white(0.28f), accentShadow = rgb(0x1874F4, 0.60f);
inline constexpr Color accentBar = rgb(0x4A95FF), accentText = rgb(0x9CC6FF), accentPill = rgb(0x1874F4, 0.38f), accentPillText = rgb(0xB9D6FF);
inline constexpr Color rowOn = rgb(0x1874F4, 0.30f), rowOnEdge = rgb(0x5FA3FF, 0.60f), rowHover = white(0.05f), rowOnInactive = white(0.10f);
inline constexpr Color rowBoth = rgb(0x1874F4, 0.42f), rowBothEdge = rgb(0x5FA3FF);                     // playing and selected
inline constexpr Color countPill = rgb(0xFFFFFF), countPillText = rgb(0x0F57C2), countPillQuiet = white(0.12f);
inline constexpr Color loop = rgb(0xFFD25C), loopFill = rgb(0xFFD25C, 0.32f), loopPill = rgb(0xFFD25C, 0.20f), onLoop = rgb(0x19191B);
inline constexpr Color gripRim = black(0.45f), knobRim = black(0.18f), hoverMark = white(0.50f);
inline constexpr Color danger = rgb(0xFF9D98), music = rgb(0xFF8F8A), closeHover = rgb(0xFE4C46, 0.90f), focusRing = rgb(0x9CC6FF), drop = rgb(0x9CC6FF);
// Tiles behind the icons of the rows, and the program's own.
inline constexpr Color tileVideo = rgb(0x9CC6FF, 0.14f), tileMusic = rgb(0xFF8F8A, 0.14f), tileFolder = white(0.08f), tileDanger = rgb(0xFF9D98, 0.14f);
inline constexpr Color appTileTop = rgb(0x5A5B5B), appTileBottom = rgb(0x2F2F30), appTileEdge = white(0.30f);
inline constexpr Color track = rgb(0xE4E7EE, 0.16f), trackOnGlass = rgb(0xE4E7EE, 0.18f), volumeFill = rgb(0xCFD1D8), volumeFillOnGlass = rgb(0xF1F2F6);
inline constexpr Color knob = rgb(0xFFFFFF), knobDisabled = rgb(0x77787C);
inline constexpr Color controlHover = white(0.13f), controlDown = white(0.07f);
inline constexpr Color button = white(0.08f), buttonEdge = white(0.12f), checkEdge = white(0.28f);
inline constexpr Color segments = black(0.24f), segmentOn = rgb(0x484949), segmentHover = white(0.06f);
inline constexpr Color field = black(0.26f), fieldEdge = rgb(0xE4E7EE, 0.10f), fieldHint = rgb(0xA3A5AB), keycapEdge = rgb(0xE4E7EE, 0.18f);
inline constexpr Color scrollThumb = white(0.30f), scrollThumbHover = white(0.45f), scrollThumbDown = white(0.55f);
// textQuiet is the darkest one for words that matter. The disabled ones are only for what cannot be used.
inline constexpr Color text = rgb(0xF1F2F6), textSecondary = rgb(0xCFD1D8), textQuiet = rgb(0xB7B9C0), textDisabled = rgb(0xF1F2F6, 0.38f);
inline constexpr Color glyph = rgb(0xF1F2F6), glyphDisabled = rgb(0xF1F2F6, 0.35f);

inline constexpr float margin = 6, gap = 6, sidebarWide = 164, sidebarSmall = 44, sheetRadius = 11, toolbar = 44, titleBlock = 53;
inline constexpr float row = 38, rowInset = 6, rowRadius = 9, footer = 52, glassInset = 10, glassTitle = 40, glassBar = 80, controlRadius = 8;

// ---- names of 1.0.0 with the nearest new value, until the last view has moved on ----------------------------------
inline constexpr Color titleHighlight = hairline, titleTop = sheetTop, titleBottom = sheet;
inline constexpr Color barHighlight = hairlineStrong, barTop = sheet, barBottom = sheetBottom;
inline constexpr Color glyphOn = onAccent, sidebar = window, divider = hairline, list = sheet;
inline constexpr Color selection = rowOn, selectionInactive = rowOnInactive, pill = segmentOn, dropOutline = drop, dropActive = drop;
inline constexpr Color panel = rgb(0x26272B), panelTitle = panel, panelEdge = buttonEdge;
inline constexpr Color menu = panel, menuHover = accent, menuSeparator = hairlineStrong;
inline constexpr Color close = closeHover, minimize = loop, zoom = accentBar, lightInactive = segmentOn;
inline constexpr float titleBarHeight = 28, menuBarHeight = 24, headerHeight = 24, controlBarHeight = 36, sidebarWidth = 220;
inline constexpr float rowHeight = 24, radius = 4, panelRadius = 8;
// ---- end of the names of 1.0.0 --------------------------------------------------------------------------------------
}  // namespace theme
}  // namespace ui
