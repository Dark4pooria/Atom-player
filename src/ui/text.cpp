#include <array>
#include <thread>
#include "ui/controls.h"
#include "ui/internal.h"

namespace ui {
namespace {

struct StyleSpec { float size; DWRITE_FONT_WEIGHT weight; bool tabular = false; };
constexpr StyleSpec kStyles[] = {
    {12, DWRITE_FONT_WEIGHT_NORMAL},           // Body
    {12, DWRITE_FONT_WEIGHT_MEDIUM},           // Medium
    {12, DWRITE_FONT_WEIGHT_SEMI_BOLD},        // BodyStrong
    {11, DWRITE_FONT_WEIGHT_NORMAL},           // Small
    {11, DWRITE_FONT_WEIGHT_MEDIUM},           // SmallMedium
    {11, DWRITE_FONT_WEIGHT_SEMI_BOLD},        // Heading
    {12, DWRITE_FONT_WEIGHT_SEMI_BOLD},        // Title
    {13, DWRITE_FONT_WEIGHT_SEMI_BOLD},        // Name
    {15, DWRITE_FONT_WEIGHT_SEMI_BOLD},        // Page
    {12, DWRITE_FONT_WEIGHT_MEDIUM, true},     // Time
    {11, DWRITE_FONT_WEIGHT_NORMAL, true},     // TimeSmall
    {17, DWRITE_FONT_WEIGHT_SEMI_BOLD},        // Large
    {22, DWRITE_FONT_WEIGHT_SEMI_BOLD},        // Display
};
constexpr size_t kStyleCount = std::size(kStyles);
static_assert(kStyleCount == static_cast<size_t>(TextStyle::Display) + 1);

// Inter, right from the program's own bytes: no file on disk, nothing installed. Other scripts come from Windows' fonts by themselves.
struct BuiltInFont {
    ComPtr<IDWriteInMemoryFontFileLoader> loader;
    ComPtr<IDWriteFontCollection1> collection;
};

struct Fonts {
    std::array<Font, kStyleCount> styles;
    std::array<ComPtr<IDWriteInlineObject>, kStyleCount> ellipsis;
    ComPtr<IDWriteTypography> tabular;
    BuiltInFont inter;
    bool ready = false;
};
Fonts g_fonts;
bool g_systemFontOnly = false;
std::jthread g_reader;                            // has g_fonts to itself until it is joined

// The resource lives as long as the program. With an owner DirectWrite reads it in place instead of making a copy.
struct ResourceOwner final : IUnknown {
    STDMETHOD(QueryInterface)(REFIID id, void** out) override {
        *out = id == __uuidof(IUnknown) ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return 1; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
};

void unload(BuiltInFont& font, IDWriteFactory* factory) {
    font.collection.Reset();
    if (font.loader && factory) factory->UnregisterFontFileLoader(font.loader.Get());
    font.loader.Reset();
}

bool load(BuiltInFont& font, IDWriteFactory* factory) {
    static ResourceOwner owner;
    const HMODULE self = GetModuleHandleW(nullptr);
    const HRSRC entry = FindResourceW(self, L"INTER", RT_RCDATA);
    const HGLOBAL handle = entry ? LoadResource(self, entry) : nullptr;
    const void* bytes = handle ? LockResource(handle) : nullptr;
    ComPtr<IDWriteFactory5> modern;
    if (!bytes || FAILED(factory->QueryInterface(IID_PPV_ARGS(&modern))) || FAILED(modern->CreateInMemoryFontFileLoader(&font.loader)) ||
        FAILED(modern->RegisterFontFileLoader(font.loader.Get())))
        return false;
    ComPtr<IDWriteFontFile> file;
    ComPtr<IDWriteFontSetBuilder1> builder;
    ComPtr<IDWriteFontSet> set;
    return SUCCEEDED(font.loader->CreateInMemoryFontFileReference(modern.Get(), bytes, SizeofResource(self, entry), &owner, &file)) &&
           SUCCEEDED(modern->CreateFontSetBuilder(&builder)) && SUCCEEDED(builder->AddFontFile(file.Get())) && SUCCEEDED(builder->CreateFontSet(&set)) &&
           SUCCEEDED(modern->CreateFontCollectionFromFontSet(set.Get(), &font.collection));
}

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

struct Typeface { const wchar_t* name; IDWriteFontCollection* collection; float lineSpacing; };    // collection null: Windows' own fonts

ComPtr<IDWriteTextFormat> makeFormat(IDWriteFactory* factory, const Typeface& face, StyleSpec spec, bool wrap) {
    ComPtr<IDWriteTextFormat> format;
    if (FAILED(factory->CreateTextFormat(face.name, face.collection, spec.weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, spec.size, L"", &format)))
        return nullptr;
    format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (wrap && face.lineSpacing != 1) format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_PROPORTIONAL, face.lineSpacing, face.lineSpacing);
    return format;
}

void loadFonts(IDWriteFactory* factory) {
    g_fonts.ready = true;
    if (!factory) return;
    // Lines of Inter lie closer together than those of Segoe UI. 1.115 gives the same 1.35 em as the design and nearly that of 1.0.0.
    Typeface face{L"Inter", nullptr, 1.115f};
    ComPtr<IDWriteFontFamily> family;
    if (!g_systemFontOnly && load(g_fonts.inter, factory)) family = findFamily(face.collection = g_fonts.inter.collection.Get(), face.name);
    if (!family) {
        unload(g_fonts.inter, factory);
        ComPtr<IDWriteFontCollection> system;
        if (FAILED(factory->GetSystemFontCollection(&system))) return;
        face = {L"Segoe UI Variable Text", nullptr, 1};
        family = findFamily(system.Get(), face.name);
        if (!family) family = findFamily(system.Get(), face.name = L"Segoe UI");
    }
    for (size_t i = 0; i < kStyleCount; ++i) {
        Font& f = g_fonts.styles[i];
        f.line = makeFormat(factory, face, kStyles[i], false);
        f.wrapped = makeFormat(factory, face, kStyles[i], true);
        f.capHeight = kStyles[i].size * capHeightPerEm(family.Get(), kStyles[i].weight);
    }
    if (SUCCEEDED(factory->CreateTypography(&g_fonts.tabular)))
        g_fonts.tabular->AddFontFeature({DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1});
}

// Ends a line that is too long for its box in "...". The sign costs a millisecond per weight, so it waits for the first such line.
void shorten(IDWriteTextLayout* layout, size_t style, float width) {
    DWRITE_TEXT_METRICS m;
    if (FAILED(layout->GetMetrics(&m)) || m.width <= width) return;
    auto& sign = g_fonts.ellipsis[style];
    if (!sign) directWrite()->CreateEllipsisTrimmingSign(g_fonts.styles[style].line.Get(), &sign);
    constexpr DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    if (sign) layout->SetTrimming(&trimming, sign.Get());
}

DWRITE_TEXT_ALIGNMENT alignment(Align a) {
    return a == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER : a == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING;
}

}  // namespace

void prepareFonts() {
    ComPtr<IDWriteFactory> factory = directWrite();
    if (!factory || g_reader.joinable() || g_fonts.ready) return;
    g_reader = std::jthread([factory] {           // holds the factory: a program that ends at once gives up its own first
        loadFonts(factory.Get());
        for (const TextStyle style : {TextStyle::Body, TextStyle::Medium, TextStyle::BodyStrong}) {       // the first line of each weight takes longest
            ComPtr<IDWriteTextLayout> line;
            DWRITE_TEXT_METRICS m;
            IDWriteTextFormat* format = g_fonts.styles[static_cast<size_t>(style)].line.Get();
            if (format && SUCCEEDED(factory->CreateTextLayout(L"Atom", 4, format, 100, 100, &line))) line->GetMetrics(&m);
        }
    });
}

const Font& font(TextStyle style) {
    if (g_reader.joinable()) g_reader.join();
    if (!g_fonts.ready) loadFonts(directWrite());
    return g_fonts.styles[static_cast<size_t>(style)];
}

void releaseFonts() {
    if (g_reader.joinable()) g_reader.join();
    g_fonts.styles = {};                          // these two hold on to the collection
    g_fonts.ellipsis = {};
    unload(g_fonts.inter, directWrite());
    g_fonts = {};
}

void useSystemFontOnly(bool on) {
    releaseFonts();
    g_systemFontOnly = on;
}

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
    const auto index = static_cast<size_t>(style);
    if (kStyles[index].tabular && g_fonts.tabular) layout->SetTypography(g_fonts.tabular.Get(), {0, length});
    if (!wrap) shorten(layout.Get(), index, box.w);
    return layout;
}

float measureText(std::wstring_view text, TextStyle style) {
    if (text.empty()) return 0;
    const auto layout = textLayout(text, style, false, {1e6f, 100}, Align::Left);
    DWRITE_TEXT_METRICS m{};
    if (layout) layout->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}

Wrapped measureWrapped(std::wstring_view text, TextStyle style, float width) {
    if (text.empty()) return {};
    const auto layout = textLayout(text, style, true, {width, 0}, Align::Left);
    DWRITE_TEXT_METRICS m{};
    if (!layout || FAILED(layout->GetMetrics(&m))) return {};
    return {{m.width, m.height}, static_cast<int>(m.lineCount)};
}

}  // namespace ui
