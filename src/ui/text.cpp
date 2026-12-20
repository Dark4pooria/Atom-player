#include <array>
#include "ui/internal.h"

namespace ui {
namespace {

struct StyleSpec { float size; DWRITE_FONT_WEIGHT weight; };
constexpr StyleSpec kStyles[] = {
    {12, DWRITE_FONT_WEIGHT_NORMAL},       // Body
    {12, DWRITE_FONT_WEIGHT_SEMI_BOLD},    // BodyStrong
    {11, DWRITE_FONT_WEIGHT_NORMAL},       // Small
    {11, DWRITE_FONT_WEIGHT_SEMI_BOLD},    // Heading
    {12, DWRITE_FONT_WEIGHT_SEMI_BOLD},    // Title
    {11.5f, DWRITE_FONT_WEIGHT_NORMAL},    // Time
    {17, DWRITE_FONT_WEIGHT_NORMAL},       // Large
    {22, DWRITE_FONT_WEIGHT_NORMAL},       // Display
};
constexpr size_t kStyleCount = std::size(kStyles);
static_assert(kStyleCount == static_cast<size_t>(TextStyle::Display) + 1);

struct Fonts {
    std::array<Font, kStyleCount> styles;
    ComPtr<IDWriteTypography> tabular;
    bool ready = false;
};
Fonts g_fonts;

ComPtr<IDWriteFontFamily> findFamily(IDWriteFontCollection* collection, const wchar_t* name) {
    UINT32 index = 0;
    BOOL exists = FALSE;
    ComPtr<IDWriteFontFamily> family;
    if (SUCCEEDED(collection->FindFamilyName(name, &index, &exists)) && exists) collection->GetFontFamily(index, &family);
    return family;
}

float capHeightPerEm(IDWriteFontFamily* family, DWRITE_FONT_WEIGHT weight) {
    ComPtr<IDWriteFont> face;
    if (!family || FAILED(family->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &face))) return 0.7f;
    DWRITE_FONT_METRICS m;
    face->GetMetrics(&m);
    return static_cast<float>(m.capHeight) / m.designUnitsPerEm;
}

ComPtr<IDWriteTextFormat> makeFormat(IDWriteFactory* factory, const wchar_t* family, StyleSpec spec, bool wrap) {
    ComPtr<IDWriteTextFormat> format;
    if (FAILED(factory->CreateTextFormat(family, nullptr, spec.weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, spec.size, L"", &format)))
        return nullptr;
    format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (!wrap) {
        ComPtr<IDWriteInlineObject> ellipsis;
        constexpr DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        if (SUCCEEDED(factory->CreateEllipsisTrimmingSign(format.Get(), &ellipsis))) format->SetTrimming(&trimming, ellipsis.Get());
    }
    return format;
}

void loadFonts() {
    g_fonts.ready = true;
    IDWriteFactory* factory = directWrite();
    ComPtr<IDWriteFontCollection> collection;
    if (!factory || FAILED(factory->GetSystemFontCollection(&collection))) return;
    const wchar_t* name = theme::fontFamily;
    ComPtr<IDWriteFontFamily> family = findFamily(collection.Get(), name);
    if (!family) family = findFamily(collection.Get(), name = L"Segoe UI");
    for (size_t i = 0; i < kStyleCount; ++i) {
        Font& f = g_fonts.styles[i];
        f.line = makeFormat(factory, name, kStyles[i], false);
        f.wrapped = makeFormat(factory, name, kStyles[i], true);
        f.capHeight = kStyles[i].size * capHeightPerEm(family.Get(), kStyles[i].weight);
    }
    if (SUCCEEDED(factory->CreateTypography(&g_fonts.tabular)))
        g_fonts.tabular->AddFontFeature({DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1});
}

DWRITE_TEXT_ALIGNMENT alignment(Align a) {
    return a == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER : a == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING;
}

}  // namespace

const Font& font(TextStyle style) {
    if (!g_fonts.ready) loadFonts();
    return g_fonts.styles[static_cast<size_t>(style)];
}

void releaseFonts() { g_fonts = {}; }

ComPtr<IDWriteTextLayout> textLayout(std::wstring_view text, TextStyle style, bool wrap, Size box, Align align) {
    const Font& f = font(style);
    IDWriteTextFormat* format = wrap ? f.wrapped.Get() : f.line.Get();
    if (!format) return nullptr;
    std::wstring oneLine;                          // media titles may contain line breaks
    if (!wrap && text.find_first_of(L"\r\n") != text.npos) {
        oneLine = text;
        for (wchar_t& c : oneLine) if (c == L'\r' || c == L'\n') c = L' ';
        text = oneLine;
    }
    const auto length = static_cast<UINT32>(text.size());
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(directWrite()->CreateTextLayout(text.data(), length, format, box.w, box.h, &layout))) return nullptr;
    if (align != Align::Left) layout->SetTextAlignment(alignment(align));
    if (style == TextStyle::Time && g_fonts.tabular) layout->SetTypography(g_fonts.tabular.Get(), {0, length});
    return layout;
}

float measureText(std::wstring_view text, TextStyle style) {
    if (text.empty()) return 0;
    const auto layout = textLayout(text, style, false, {1e6f, 100}, Align::Left);
    DWRITE_TEXT_METRICS m{};
    if (layout) layout->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}

}  // namespace ui
