#include "app/library_rows.h"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "app/name_filter.h"
#include "core/format.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kPadding = 13, kGap = 10, kTile = 26, kTileRadius = 8, kIcon = 16, kPlayIcon = 14, kTime = 44, kFigure = 8, kSize = 64, kChevron = 12, kChevronAir = 3;
// The running file: position, length and a bar, on sheets from 420 on.
constexpr float kProgress = 120, kWordGap = 6, kProgressFrom = 420 - 2 - 2 * theme::rowInset, kWordsTop = 7, kWords = 15, kBarTop = 25, kBar = 4;

constexpr double kLongest = 1e9;                                     // seconds; anything longer is a broken time stamp, as formatTime() has it

Rect tileOf(Rect body) { return {body.x + kPadding, body.y + (body.h - kTile) / 2, kTile, kTile}; }
Rect rightOf(Rect body, float width) { return {body.right() - kPadding - width, body.y, width, body.h}; }
Rect timeOf(Rect body, double length) {                               // ten hours need a figure more, and so on
    float width = kTime;
    for (double most = 36'000; most <= length && most < kLongest; most *= 10) width += kFigure;
    return rightOf(body, width);
}
Rect chevronOf(Rect body) { return rightOf({body.x, body.y, body.w + kChevronAir, body.h}, kChevron); }       // its tip below the figures
Rect between(Rect tile, Rect detail) { return {tile.right() + kGap, detail.y, std::max(0.0f, detail.x - kGap - tile.right() - kGap), detail.h}; }

void paintTile(Painter& p, Rect tile, Icon icon, Color ground, Color ink, float size = kIcon) {
    p.fillRounded(tile, kTileRadius, ground);
    p.icon(icon, tile.centered(size, size), ink);
}
void paintKind(Painter& p, Rect tile, bool sound) {
    if (sound) paintTile(p, tile, Icon::Music, theme::tileMusic, theme::music);
    else paintTile(p, tile, Icon::Film, theme::tileVideo, theme::accentText);
}

// Whether Windows takes files of this kind for sound. Asked once for each: rows are painted often.
bool isSound(const std::wstring& path) {
    static std::map<std::wstring, bool> known;
    const std::wstring extension = PathFindExtensionW(path.c_str());
    const auto [kind, isNew] = known.try_emplace(extension);
    PERCEIVED type = PERCEIVED_TYPE_UNKNOWN;
    PERCEIVEDFLAG from = 0;
    if (isNew) kind->second = SUCCEEDED(AssocGetPerceivedType(extension.c_str(), &type, &from, nullptr)) && type == PERCEIVED_TYPE_AUDIO;
    return kind->second;
}

std::wstring sizeText(uint64_t bytes) {
    wchar_t text[32] = L"";
    StrFormatByteSizeW(static_cast<LONGLONG>(bytes), text, ARRAYSIZE(text));
    return text;
}

}  // namespace

std::wstring filesText(size_t count) { return std::to_wstring(count) + (count == 1 ? L" file" : L" files"); }

std::wstring roughLength(double seconds) {
    if (const long long whole = std::llround(seconds); whole < 60) return std::to_wstring(whole) + L" s";
    if (const long long minutes = std::llround(seconds / 60); minutes < 60) return std::to_wstring(minutes) + L" min";
    const long long tenths = std::llround(seconds / 360);
    const std::wstring part = tenths % 10 ? L"." + std::to_wstring(tenths % 10) : L"";
    return std::to_wstring(tenths / 10) + part + (tenths == 10 ? L" hour" : L" hours");
}

// ---- both --------------------------------------------------------------------------------------------------------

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

std::optional<size_t> LibraryRows::rowOf(size_t source) const {
    if (!filtered_) return source < all() ? std::optional(source) : std::nullopt;
    const auto at = std::ranges::lower_bound(shown_, source);
    return at != shown_.end() && *at == source ? std::optional<size_t>(at - shown_.begin()) : std::nullopt;
}

std::wstring LibraryRows::tooltip(size_t row, Rect body) const {
    if (std::wstring reason = problem(source(row)); !reason.empty()) return reason;
    const std::wstring whole = displayName(name(source(row)));
    return measureText(whole, current(row) ? TextStyle::BodyStrong : TextStyle::Medium) > nameBounds(row, body).w ? whole : L"";
}

// ---- the playlist ------------------------------------------------------------------------------------------------

std::wstring PlaylistRows::problem(size_t source) const {
    const MediaItem& item = playlist_.at(source);
    if (!item.failed) return {};
    return item.failure.empty() ? L"This file could not be played. It may be damaged, missing or of an unknown kind." : item.failure;
}

std::wstring PlaylistRows::summary() const {
    if (playlist_.empty()) return L"No files";
    double total = 0;
    for (size_t i = 0; i < playlist_.size(); ++i) {
        const double length = playlist_.at(i).duration;
        if (!(length >= 0 && length < kLongest)) return filesText(playlist_.size());
        total += length;
    }
    return filesText(playlist_.size()) + L", " + roughLength(total) + L" in total";
}

std::vector<uint32_t> PlaylistRows::ids() const {
    std::vector<uint32_t> ids(count());
    for (size_t row = 0; row < ids.size(); ++row) ids[row] = playlist_.at(source(row)).id;
    return ids;
}

double PlaylistRows::length() const { return playlist_.current() == Playlist::npos ? -1 : playlist_.at(playlist_.current()).duration; }
double PlaylistRows::done() const { return length() > 0 ? std::clamp(position_ / length(), 0.0, 1.0) : 0; }

bool PlaylistRows::setPosition(double seconds, float scale) {
    position_ = seconds;
    const long long second = static_cast<long long>(seconds), pixel = std::llround(done() * kProgress * scale);
    if (second == shownSecond_ && pixel == shownPixel_) return false;
    shownSecond_ = second;
    shownPixel_ = pixel;
    return true;
}

Rect PlaylistRows::progressBounds(Rect body) {
    if (body.w < kProgressFrom) return {};
    return {body.right() - kPadding - kProgress, body.y + kWordsTop, kProgress, kBarTop + kBar - kWordsTop};
}

Rect PlaylistRows::nameBounds(size_t row, Rect body) const {
    const Rect progress = current(row) ? progressBounds(body) : Rect{};
    return between(tileOf(body), progress.w > 0 ? Rect{progress.x, body.y, progress.w, body.h} : timeOf(body, playlist_.at(source(row)).duration));
}

void PlaylistRows::paintRow(Painter& p, size_t row, Rect r, bool selected, bool) {
    const MediaItem& item = playlist_.at(source(row));
    const Rect tile = tileOf(r);
    const bool plays = current(row);
    if (plays) paintTile(p, tile, Icon::Play, theme::accent, theme::onAccent, kPlayIcon);
    else if (item.failed) paintTile(p, tile, Icon::Warning, theme::tileDanger, theme::danger);
    else paintKind(p, tile, isSound(item.path));
    p.text(item.title, nameBounds(row, r), plays ? TextStyle::BodyStrong : TextStyle::Medium, item.failed ? theme::textQuiet : theme::text);

    const Rect progress = plays ? progressBounds(r) : Rect{};
    if (progress.w <= 0) {
        if (item.duration >= 0) p.text(formatTime(item.duration), timeOf(r, item.duration), TextStyle::TimeSmall, selected || plays ? theme::textSecondary : theme::textQuiet, Align::Right);
        return;
    }
    const Rect words{progress.x, progress.y, progress.w, kWords}, bar{progress.x, r.y + kBarTop, progress.w, kBar};
    const std::wstring now = formatTime(position_), whole = item.duration >= 0 ? L"of " + formatTime(item.duration) : L"";
    p.text(now, words, TextStyle::Heading, theme::text);
    if (measureText(now, TextStyle::Heading) + kWordGap + measureText(whole, TextStyle::TimeSmall) <= words.w)     // a broken file may claim to last for years
        p.text(whole, words, TextStyle::TimeSmall, theme::textSecondary, Align::Right);
    p.fillRounded(bar, bar.h / 2, theme::trackOnGlass);
    if (const float w = static_cast<float>(bar.w * done()); w > 0) p.fillRounded({bar.x, bar.y, std::max(w, bar.h), bar.h}, bar.h / 2, theme::accentBar);
}

// ---- a folder ----------------------------------------------------------------------------------------------------

std::wstring FolderRows::summary() const {
    if (!listing.problem.empty()) return {};
    const auto folders = static_cast<size_t>(std::ranges::count(listing.entries, FolderEntry::Kind::Folder, &FolderEntry::kind));
    const size_t files = all() - folders;
    const std::wstring first = folders ? std::to_wstring(folders) + (folders == 1 ? L" folder" : L" folders") : L"";
    if (!files) return folders ? first : L"No files";
    return first + (folders ? L", " : L"") + filesText(files);
}

Rect FolderRows::nameBounds(size_t row, Rect body) const {
    const bool folder = listing.entries[source(row)].kind == FolderEntry::Kind::Folder;
    return between(tileOf(body), folder ? chevronOf(body) : rightOf(body, kSize));
}

void FolderRows::paintRow(Painter& p, size_t row, Rect r, bool selected, bool) {
    const FolderEntry& entry = listing.entries[source(row)];
    const Rect tile = tileOf(r);
    const bool folder = entry.kind == FolderEntry::Kind::Folder;
    const Color quiet = selected ? theme::textSecondary : theme::textQuiet;
    if (folder) paintTile(p, tile, Icon::Folder, theme::tileFolder, theme::textSecondary);
    else paintKind(p, tile, entry.kind == FolderEntry::Kind::Sound);
    p.text(displayName(entry.name), nameBounds(row, r), TextStyle::Medium, theme::text);
    if (folder) p.icon(Icon::ChevronRight, chevronOf(r).centered(kChevron, kChevron), quiet);
    else p.text(sizeText(entry.size), rightOf(r, kSize), TextStyle::TimeSmall, quiet, Align::Right);
}

// ---- the list ----------------------------------------------------------------------------------------------------

bool LibraryList::onMouseDown(const MouseEvent& e) {
    if (onPress) onPress();
    return ListView::onMouseDown(e);
}

std::wstring LibraryList::tooltipAt(Point p) const {
    const std::optional<size_t> row = rowAt(p);
    return row && describe ? describe(*row) : L"";
}

std::optional<size_t> LibraryList::rowAt(Point p) const {
    const float row = std::floor((p.y - rowBounds(0).y) / theme::row);
    return bounds_.contains(p) && row >= 0 && row < static_cast<float>(model->count()) ? std::optional(static_cast<size_t>(row)) : std::nullopt;
}

}  // namespace atom
