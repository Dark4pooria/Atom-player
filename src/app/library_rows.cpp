#include "app/library_rows.h"

#include <windows.h>
#include <shlwapi.h>

#include "app/name_filter.h"
#include "core/format.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kMark = 14, kMarkLeft = 8, kNameLeft = 28, kDetailWidth = 64, kDetailRight = 16;

struct Inks { Color name, detail; };
Inks inks(bool selected) { return selected ? Inks{theme::glyphOn, theme::text} : Inks{theme::text, theme::textSecondary}; }

void paintMark(Painter& p, Icon icon, Rect row, Color ink, float size = kMark) {
    p.icon(icon, Rect{row.x + kMarkLeft, row.y, kMark, row.h}.centered(size, size), ink);
}

std::wstring sizeText(uint64_t bytes) {
    wchar_t text[32] = L"";
    StrFormatByteSizeW(static_cast<LONGLONG>(bytes), text, ARRAYSIZE(text));
    return text;
}

}  // namespace

Rect nameColumn(Rect row) { return {row.x + kNameLeft, row.y, row.w - kNameLeft - kDetailWidth - kDetailRight - 12, row.h}; }
Rect detailColumn(Rect row) { return {row.right() - kDetailWidth - kDetailRight, row.y, kDetailWidth, row.h}; }

void LibraryRows::filter(const std::wstring& query) {
    NameFilter wanted(query);
    filtered_ = !wanted.empty();
    shown_.clear();
    if (!filtered_) return;
    for (size_t i = 0, n = all(); i < n; ++i) if (wanted.matches(name(i))) shown_.push_back(i);
}

std::vector<size_t> LibraryRows::sources(std::vector<size_t> rows) const {
    for (size_t& row : rows) row = source(row);
    return rows;
}

std::wstring PlaylistRows::problem(size_t source) const {
    const MediaItem& item = playlist_.at(source);
    if (!item.failed) return {};
    return item.failure.empty() ? L"This file could not be played. It may be damaged, missing or of an unknown kind." : item.failure;
}

std::vector<uint32_t> PlaylistRows::ids() const {
    std::vector<uint32_t> ids(count());
    for (size_t row = 0; row < ids.size(); ++row) ids[row] = playlist_.at(source(row)).id;
    return ids;
}

void PlaylistRows::paintRow(Painter& p, size_t row, Rect r, bool selected, bool) {
    const size_t at = source(row);
    const MediaItem& item = playlist_.at(at);
    const bool current = at == playlist_.current();
    Inks ink = inks(selected);
    if (item.failed) {
        ink.name = ink.detail = selected ? theme::text : theme::textQuiet;
        paintMark(p, Icon::Warning, r, ink.name);
    } else if (current) {
        ink.name = theme::glyphOn;
        paintMark(p, Icon::Play, r, theme::glyphOn, 12);
    }
    p.text(item.title, nameColumn(r), current ? TextStyle::BodyStrong : TextStyle::Body, ink.name);
    if (item.duration >= 0) p.text(formatTime(item.duration), detailColumn(r), TextStyle::Time, ink.detail, Align::Right);
}

void FolderRows::paintRow(Painter& p, size_t row, Rect r, bool selected, bool) {
    const FolderEntry& entry = listing.entries[source(row)];
    const Inks ink = inks(selected);
    const bool folder = entry.kind == FolderEntry::Kind::Folder;
    paintMark(p, folder ? Icon::Folder : entry.kind == FolderEntry::Kind::Sound ? Icon::Music : Icon::Film, r, folder ? theme::glyph : ink.detail);
    p.text(displayName(entry.name), nameColumn(r), TextStyle::Body, ink.name);
    if (folder) p.icon(Icon::ChevronRight, Rect{r.right() - kDetailRight - 10, r.y, 10, r.h}.centered(10, 10), ink.detail);
    else p.text(sizeText(entry.size), detailColumn(r), TextStyle::Time, ink.detail, Align::Right);
}

}  // namespace atom
