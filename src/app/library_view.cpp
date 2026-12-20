#include "app/library_view.h"

#include <algorithm>
#include <cmath>

#include "app/library_notices.h"
#include "app/library_rows.h"
#include "app/library_sidebar.h"
#include "app/path_bar.h"
#include "app/user_folders.h"
#include "core/format.h"
#include "core/media_types.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kColumnsHeight = 20, kSearchHeight = 19, kSearchWidth = 160, kScrollEdge = 26;
constexpr int kSlowReadMs = 300;

std::wstring join(const std::wstring& folder, const std::wstring& name) { return folder.ends_with(L'\\') ? folder + name : folder + L'\\' + name; }

class List : public ListView {
public:
    std::function<void()> onPress;
    std::function<std::wstring(size_t row)> describe;                 // tooltip
    bool onMouseDown(const MouseEvent& e) override {
        onPress();
        return ListView::onMouseDown(e);
    }
    std::wstring tooltipAt(Point p) const override {
        const std::optional<size_t> row = rowAt(p);
        return row ? describe(*row) : L"";
    }
private:
    std::optional<size_t> rowAt(Point p) const {                      // the boundary half a row further up or down is the row's own
        constexpr float half = theme::rowHeight / 2;
        std::optional<size_t> row = dropIndexAt({p.x, p.y - half});
        if (!row)
            if (const auto next = dropIndexAt({p.x, p.y + half}); next && *next) row = *next - 1;
        return row && *row < model->count() ? row : std::nullopt;
    }
};

}  // namespace

struct LibraryView::Impl {
    Impl(LibraryView& v, App& a, CommandHost& h) : view(v), app(a), host(h), playlist(a.playlist()), reader([this](FolderListing l) { show(std::move(l)); }) {
        sidebar = view.emplace<LibrarySidebar>();
        sidebar->onSelect = [this](Section s) { open(s); };
        sidebar->onPreviewClick = [this] { if (view.onPreviewClick) view.onPreviewClick(); };
        path = view.emplace<PathBar>();
        path->onOpen = [this](size_t depth) { goUpTo(depth); };
        search = view.emplace<SearchField>();
        search->onChange = [this](const std::wstring&) { filterChanged(); };
        dropArea = view.emplace<DropArea>([this] { runCommand(Cmd::OpenFiles, app, host); });
        notice = view.emplace<LibraryNotice>();
        list = view.emplace<List>();
        list->model = &playlist;
        list->onPress = [this] { search->setFocused(false); };
        list->describe = [this](size_t row) { return describe(row); };
        list->onActivate = [this](size_t row) { activate(row); };
        list->onDelete = [this](std::vector<size_t> rows) { remove(std::move(rows)); };
        list->onReorder = [this](std::vector<size_t> rows, size_t before) { app.moveItems(std::move(rows), before); };
        list->onContextMenu = [this](std::vector<size_t> rows, POINT at) { contextMenu(std::move(rows), at); };
        reloadPlaylist();
    }

    LibraryView& view;
    App& app;
    CommandHost& host;
    LibrarySidebar* sidebar; PathBar* path; SearchField* search; DropArea* dropArea; LibraryNotice* notice; List* list;

    PlaylistRows playlist;
    std::vector<uint32_t> playlistIds;                                // of the rows on show, to keep the selection on its files
    struct Mark { size_t current = Playlist::npos; double duration = -1; bool operator==(const Mark&) const = default; } mark;
    FolderRows folder;
    FolderReader reader;

    Section section = Section::Playlist;
    std::wstring root;                                                // of the section
    std::vector<std::wstring> below;                                  // subfolders entered
    std::wstring cameFrom;                                            // selected again after going up
    bool reading = false, slow = false;                               // the list keeps its rows until the answer comes or takes too long
    bool framed = false;                                              // dragged files go to the end of the playlist
    bool searchWasFocused = false;

    // The list follows the section with a short delay, so its own actions go by its rows.
    bool showsPlaylist() const { return list->model == &playlist; }
    LibraryRows& rows() { return showsPlaylist() ? static_cast<LibraryRows&>(playlist) : folder; }

    Rect mainArea() const {
        const Rect b = view.bounds();
        const float top = b.y + theme::headerHeight;
        return {b.x + theme::sidebarWidth, top, b.w - theme::sidebarWidth, b.bottom() - top};
    }

    // ---- sections and folders ----

    void open(Section s) {
        const bool again = s == section;
        section = s;
        below.clear();
        cameFrom.clear();
        sidebar->select(s);
        if (s != Section::Playlist) {
            root = userFolderPath(static_cast<UserFolder>(static_cast<int>(s) - 1));
            return openFolder();
        }
        reader.cancel();
        stopReading();
        leaveSearch();
        path->setPath({sectionName(s)});
        if (!again || !showsPlaylist()) {
            list->model = &playlist;
            playlistIds.clear();
            list->setSelection({});
        }
        reloadPlaylist();
        revealCurrent();
    }

    void openFolder() {
        leaveSearch();
        std::vector<std::wstring> names{sectionName(section)}, trail{root};
        for (const std::wstring& name : below) {
            names.push_back(displayName(name));
            trail.push_back(join(trail.back(), name));
        }
        path->setPath(std::move(names));
        if (root.empty()) return show({.problem = L"Windows does not know where it is."});
        reading = true;
        slow = false;
        view.startTimer(kSlowReadMs);
        reader.read(std::move(trail));
    }

    void goUpTo(size_t depth) {
        cameFrom = below[depth];
        below.resize(depth);
        openFolder();
    }

    void stopReading() {
        reading = slow = false;
        view.stopTimer();
    }

    void show(FolderListing listing) {
        stopReading();
        const bool refreshed = !showsPlaylist() && folder.listing.path == listing.path;
        folder.listing = std::move(listing);
        folder.filter(search->text());
        list->model = &folder;
        list->setSelection({});
        list->modelChanged();
        if (!refreshed) list->scrollTo(0);
        const auto& entries = folder.listing.entries;
        const auto back = std::ranges::find(entries, cameFrom, &FolderEntry::name);
        if (!cameFrom.empty() && back != entries.end() && !folder.filtered()) {
            const size_t row = back - entries.begin();
            list->setSelection({row});
            list->scrollTo(row);
        }
        cameFrom.clear();
        arrange();
    }

    // ---- the playlist ----

    void reloadPlaylist() {
        playlist.filter(search->text());
        if (std::vector<uint32_t> ids = playlist.ids(); ids != playlistIds) {
            std::vector<uint32_t> chosen;
            for (const size_t row : list->selection()) if (row < playlistIds.size()) chosen.push_back(playlistIds[row]);
            std::ranges::sort(chosen);
            playlistIds = std::move(ids);
            std::vector<size_t> again;
            for (size_t row = 0; row < playlistIds.size() && again.size() < chosen.size(); ++row)
                if (std::ranges::binary_search(chosen, playlistIds[row])) again.push_back(row);
            list->modelChanged();
            list->setSelection(std::move(again));
        }
        arrange();
    }

    void playbackChanged() {
        const PlayerState& player = app.player();
        sidebar->setPreview(player.hasVideo);            // also while the next file opens: its last frame stays until then
        const size_t current = app.playlist().current();
        const Mark now{current, current == Playlist::npos ? -1 : app.playlist().at(current).duration};
        if (now == mark) return;
        const bool moved = std::exchange(mark, now).current != current;
        if (!showsPlaylist()) return;
        list->invalidate();
        if (moved) revealCurrent();
    }

    void revealCurrent() {
        const size_t current = app.playlist().current();
        if (current != Playlist::npos && !playlist.filtered()) list->scrollTo(current);
    }

    // ---- what the list's rows do ----

    void activate(size_t row) {
        if (showsPlaylist()) {
            leaveSearchField();
            return app.playIndex(playlist.source(row));
        }
        const FolderEntry& entry = folder.listing.entries[folder.source(row)];
        if (entry.kind == FolderEntry::Kind::Folder) {
            if (reading) return;                                      // these are still the rows of the last folder
            below.push_back(entry.name);
            return openFolder();
        }
        leaveSearchField();
        std::vector<size_t> chosen = list->selection();
        if (chosen.empty()) chosen = {row};
        app.openPaths(paths(chosen), App::Open::PlayNow);
    }

    std::vector<std::wstring> paths(const std::vector<size_t>& chosen) const {
        std::vector<std::wstring> result;
        for (const size_t at : folder.sources(chosen)) result.push_back(join(folder.listing.path, folder.listing.entries[at].name));
        return result;
    }

    void remove(std::vector<size_t> chosen) {
        if (!showsPlaylist() || chosen.empty()) return;
        const size_t next = chosen.front();
        app.removeItems(playlist.sources(std::move(chosen)));
        reloadPlaylist();
        if (!playlist.count()) return;
        list->setSelection({std::min(next, playlist.count() - 1)});
    }

    std::wstring describe(size_t row) {
        const LibraryRows& shown = rows();
        if (std::wstring problem = shown.problem(shown.source(row)); !problem.empty()) return problem;
        const std::wstring name = displayName(shown.name(shown.source(row)));
        return measureText(name, TextStyle::Body) > nameColumn(list->bounds()).w ? name : L"";
    }

    void contextMenu(std::vector<size_t> chosen, POINT at) {
        enum { kPlay = 1, kOpen, kAdd, kRemove, kRemoveAll };
        std::vector<MenuItem> items;
        if (showsPlaylist()) {
            items = {{.id = kPlay, .text = L"Play", .shortcut = L"Enter", .enabled = chosen.size() == 1}, MenuItem::line(),
                     {.id = kRemove, .text = L"Remove", .shortcut = L"Delete", .enabled = !chosen.empty()}, {.id = kRemoveAll, .text = L"Remove all"}};
        } else if (!chosen.empty()) {
            const bool oneFolder = chosen.size() == 1 && folder.listing.entries[folder.source(chosen[0])].kind == FolderEntry::Kind::Folder;
            if (oneFolder) items.push_back({.id = kOpen, .text = L"Open", .shortcut = L"Enter"});
            items.push_back({.id = kPlay, .text = L"Play", .shortcut = oneFolder ? L"" : L"Enter"});
            items.push_back({.id = kAdd, .text = L"Add to playlist"});
        }
        const LibraryRows* before = &rows();
        const int choice = trackMenu(view.window()->hwnd(), at, items).id;
        if (before != &rows()) return;                                // a folder arrived while the menu was open
        chosen = list->selection();                                   // the playlist may have changed as well
        if (choice == kRemoveAll) return app.clearPlaylist();
        if (!choice || chosen.empty()) return;
        switch (choice) {
        case kOpen: return activate(chosen[0]);
        case kPlay: return showsPlaylist() ? activate(chosen[0]) : app.openPaths(paths(chosen), App::Open::PlayNow);
        case kAdd: return app.openPaths(paths(chosen), App::Open::Append);
        case kRemove: return remove(std::move(chosen));
        }
    }

    // ---- search ----

    void filterChanged() {
        if (showsPlaylist()) {
            reloadPlaylist();
        } else {
            folder.filter(search->text());
            list->setSelection({});
            list->modelChanged();
            arrange();
        }
        const std::vector<size_t> chosen = list->selection();
        list->scrollTo(chosen.empty() ? 0 : chosen[0]);
    }
    void clearSearch() {
        if (search->text().empty()) return;
        search->setText({});
        filterChanged();
    }
    void leaveSearchField() { search->setFocused(false); }
    void leaveSearch() {                                              // the rows are about to be replaced
        leaveSearchField();
        search->setText({});
    }

    // ---- what is on show ----

    std::optional<LibraryNotice::Content> noticeText() const {
        if (slow) return LibraryNotice::Content{Icon::Folder, L"Reading the folder\u2026"};
        const LibraryRows& shown = showsPlaylist() ? static_cast<const LibraryRows&>(playlist) : folder;
        if (!showsPlaylist() && !folder.listing.problem.empty()) return LibraryNotice::Content{Icon::Warning, L"This folder cannot be opened", folder.listing.problem};
        if (!shown.all()) return LibraryNotice::Content{Icon::Folder, L"Nothing to play here", L"This folder has no video or sound files."};
        if (!shown.count()) return LibraryNotice::Content{Icon::Search, L"No matches", L"No name contains \u201C" + search->text() + L"\u201D."};
        return std::nullopt;
    }

    void arrange() {
        const bool empty = showsPlaylist() && !playlist.all() && !slow;
        const auto text = empty ? std::nullopt : noticeText();
        if (text) notice->set(*text);
        const bool hadList = list->visible();
        dropArea->setVisible(empty);
        notice->setVisible(text.has_value());
        list->setVisible(!empty && !text);
        list->reorderable = showsPlaylist() && !playlist.filtered();
        if (hadList || list->visible()) view.invalidate();            // the column headings belong to the view
    }

    // ---- files dragged over the window ----

    std::optional<size_t> insertAt(Point p) const {
        return list->visible() && list->reorderable ? list->dropIndexAt(p) : std::nullopt;
    }
    void setFramed(bool on) {
        if (on == framed) return;
        framed = on;
        view.invalidate();
    }
    void scrollNear(Point p) {                                        // called again and again while the files hover
        const Rect area = list->bounds();
        const std::optional<size_t> first = list->dropIndexAt({p.x, area.y}), last = list->dropIndexAt({p.x, area.bottom() - 1});
        if (p.y < area.y + kScrollEdge && first && *first) list->scrollTo(*first - 1);
        else if (p.y > area.bottom() - kScrollEdge && last) list->scrollTo(std::min(*last, playlist.count() - 1));
    }
};

LibraryView::LibraryView(App& app, CommandHost& host) : impl_(std::make_unique<Impl>(*this, app, host)) {
    impl_->path->setPath({sectionName(Section::Playlist)});
}
LibraryView::~LibraryView() = default;

void LibraryView::refresh(uint32_t changes) {
    Impl& d = *impl_;
    if (changes & kPlaylist) {
        d.sidebar->setCount(d.app.playlist().size());
        if (d.showsPlaylist()) d.reloadPlaylist();
    }
    if (changes & (kPlaylist | kCurrent | kPlayback)) d.playbackChanged();
}

void LibraryView::focusSearch() { impl_->search->setFocused(true); }
bool LibraryView::typing() const { return impl_->search->focused(); }
void LibraryView::stopTyping() {
    impl_->searchWasFocused = false;
    impl_->leaveSearchField();
}
bool LibraryView::onChar(wchar_t c) { return impl_->search->onChar(c); }

bool LibraryView::onKey(WPARAM vk, bool ctrl, bool shift) {
    Impl& d = *impl_;
    const bool typing = d.search->focused();
    if (vk == VK_ESCAPE) {
        if (!typing && d.search->text().empty()) return false;
        d.search->text().empty() ? d.leaveSearchField() : d.clearSearch();
        return true;
    }
    if (d.search->onKey(vk, ctrl)) return true;
    if (vk == VK_BACK && !d.below.empty()) {
        d.goUpTo(d.below.size() - 1);
        return true;
    }
    if (!d.list->visible()) return false;
    if (typing) {                                                     // the keys that mean nothing to a line of text
        if (vk != VK_UP && vk != VK_DOWN && vk != VK_PRIOR && vk != VK_NEXT && vk != VK_RETURN) return false;
        if (vk == VK_RETURN && d.list->selection().empty()) {
            d.activate(0);
            return true;
        }
    }
    return d.list->onKey(vk, ctrl, shift);
}

Rect LibraryView::previewSlot() const { return visible() ? impl_->sidebar->previewSlot() : Rect{}; }

void LibraryView::dragOver(std::optional<Point> p) {
    Impl& d = *impl_;
    const std::optional<size_t> line = p ? d.insertAt(*p) : std::nullopt;
    if (line) d.scrollNear(*p);
    d.list->setDropMarker(p ? d.insertAt(*p) : std::nullopt);
    d.dropArea->setActive(p.has_value());
    d.setFramed(p && !line && !d.dropArea->visible());
}

size_t LibraryView::dropIndex(Point p) const { return impl_->insertAt(p).value_or(impl_->app.playlist().size()); }

void LibraryView::setWindowActive(bool active) {
    Impl& d = *impl_;
    if (active == d.list->windowActive) return;
    d.list->windowActive = active;
    d.list->invalidate();
    d.sidebar->setWindowActive(active);
    if (!active) d.searchWasFocused = d.search->focused();
    d.search->setFocused(active && d.searchWasFocused);
}

void LibraryView::layout() {
    Impl& d = *impl_;
    const Rect main = d.mainArea(), header{main.x, bounds_.y, main.w, theme::headerHeight};
    d.sidebar->setBounds({bounds_.x, bounds_.y, theme::sidebarWidth, bounds_.h});
    const float search = std::clamp(std::floor(header.w * 0.45f), 60.0f, kSearchWidth);
    d.search->setBounds({header.right() - search - 8, header.y + 2, search, kSearchHeight});
    d.path->setBounds({header.x, header.y, header.w - search - 16, header.h - 1});
    d.dropArea->setBounds(main);
    d.notice->setBounds(main);
    d.list->setBounds({main.x, main.y + kColumnsHeight, main.w, std::max(0.0f, main.h - kColumnsHeight)});
}

void LibraryView::paint(Painter& p) {
    const Impl& d = *impl_;
    const Rect main = d.mainArea(), header{main.x, bounds_.y, main.w, theme::headerHeight};
    p.gradient(header, 0, rgb(0x3A3A3A), rgb(0x2A2A2A));
    p.line({header.x, header.bottom() - 0.5f}, {header.right(), header.bottom() - 0.5f}, theme::divider);
    if (!d.list->visible()) return;
    const Rect columns{main.x, main.y, main.w, kColumnsHeight};
    p.fill(columns, rgb(0x262626));
    p.line({columns.x, columns.bottom() - 0.5f}, {columns.right(), columns.bottom() - 0.5f}, rgb(0x141414));
    p.text(L"Name", nameColumn(columns), TextStyle::Small, theme::textSecondary);
    p.text(d.showsPlaylist() ? L"Duration" : L"Size", detailColumn(columns), TextStyle::Small, theme::textSecondary, Align::Right);
}

void LibraryView::paintOver(Painter& p) {
    const Impl& d = *impl_;
    if (d.framed) p.strokeRounded((d.list->visible() ? d.list->bounds() : d.mainArea()).inset(2, 2), 5, theme::dropActive, 2);
}

void LibraryView::onTimer() {
    stopTimer();
    impl_->slow = impl_->reading;
    impl_->arrange();
}

}  // namespace atom
