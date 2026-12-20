// Colours sampled from VLC for macOS (docs/reference) and shared metrics. DIPs.
#pragma once
#include <cstdint>

namespace ui {

struct Color { float r = 0, g = 0, b = 0, a = 1; };
constexpr Color rgb(uint32_t hex, float a = 1.0f) {
    return {((hex >> 16) & 255) / 255.0f, ((hex >> 8) & 255) / 255.0f, (hex & 255) / 255.0f, a};
}

namespace theme {
// Title bar and control bar: vertical gradients with a light hairline on top.
inline constexpr Color titleHighlight = rgb(0x444644), titleTop = rgb(0x323232), titleBottom = rgb(0x0E0E0E);
inline constexpr Color barHighlight = rgb(0x4A4B4A), barTop = rgb(0x3D3E3D), barBottom = rgb(0x121112);
inline constexpr Color buttonTop = rgb(0x424341), buttonBottom = rgb(0x2A2C2C), buttonEdge = rgb(0x121212);
inline constexpr Color buttonHoverTop = rgb(0x50514F), buttonHoverBottom = rgb(0x363838);
inline constexpr Color buttonDownTop = rgb(0x262727), buttonDownBottom = rgb(0x1E1F1F);
inline constexpr Color buttonOnTop = rgb(0x6E6E70), buttonOnBottom = rgb(0x565658);      // toggled
inline constexpr Color glyph = rgb(0xC9C9C9), glyphOn = rgb(0xFFFFFF), glyphDisabled = rgb(0x6A6A6A);
inline constexpr Color trough = rgb(0x141414), troughEdge = rgb(0x3A3A3A), played = rgb(0x5A5A5A), loopFill = rgb(0x8A8A8A);
inline constexpr Color knob = rgb(0xFFFFFF), marker = rgb(0xE4E4E4);
// Library
inline constexpr Color sidebar = rgb(0x2B2B2B), divider = rgb(0x0C0C0C);
inline constexpr Color list = rgb(0x1E1E1E), listAlt = rgb(0x232323), selection = rgb(0x565656), selectionInactive = rgb(0x3E3E3E), rowHover = rgb(0x2C2C2C);
inline constexpr Color pill = rgb(0x6B6B6B), dropOutline = rgb(0x7A7A7A), dropActive = rgb(0xE4E4E4);
// Panels and menus
inline constexpr Color panel = rgb(0x353535), panelTitle = rgb(0x252525), panelEdge = rgb(0x5A5A5A), tabOff = rgb(0x3B3B41), tabOn = rgb(0x656567), tabEdge = rgb(0x8E8E94);
inline constexpr Color menu = rgb(0x2E2E2E), menuHover = rgb(0x5A5A5A), menuSeparator = rgb(0x454545);
inline constexpr Color field = rgb(0x171717), fieldEdge = rgb(0x5A5A5A), focusRing = rgb(0xA8A8A8);
// Text. textQuiet is the darkest grey for words that matter: 4.5:1 on the sidebar and the lists. textDisabled is only for what cannot be used.
inline constexpr Color text = rgb(0xE6E6E6), textSecondary = rgb(0xA6A6A6), textQuiet = rgb(0x949494), textDisabled = rgb(0x6E6E6E);
// Window buttons
inline constexpr Color close = rgb(0xFF5F57), minimize = rgb(0xFEBC2E), zoom = rgb(0x28C840), lightInactive = rgb(0x555555);

inline constexpr float titleBarHeight = 28, menuBarHeight = 24, headerHeight = 24, controlBarHeight = 36, sidebarWidth = 220;
inline constexpr float rowHeight = 24, radius = 4, panelRadius = 8;
inline constexpr wchar_t fontFamily[] = L"Segoe UI Variable Text";   // falls back to Segoe UI
}  // namespace theme
}  // namespace ui
