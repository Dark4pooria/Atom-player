#include "app/library_view.h"

#include <algorithm>

#include "app/library_layout.h"
#include "app/library_notices.h"
#include "app/library_rows.h"
#include "app/library_sidebar.h"
#include "app/path_bar.h"
#include "app/toolbar.h"
#include "app/user_folders.h"
#include "core/format.h"
#include "core/media_types.h"

namespace atom {
namespace {

using namespace ui;

constexpr float kEdge = 1, kListBelow = 3, kScrollEdge = 26, kRepeatTop = 15, kRepeatRight = 15, kRepeatWord = 52, kRepeatGap = 8;
constexpr int kSlowReadMs = 300;

std::wstring join(const std::wstring& folder, const std::wstring& name) { return folder.ends_with(L'\\') ? folder + name : folder + L'\\' + name; }

}  // namespace

struct LibraryView::Impl {
    Impl(LibraryView& v, App& a, CommandHost& h) : view(v), app(a), host(h), playlist(a.playlist()), reader([this](FolderListing l) { show(std::move(l)); }) {
        sidebar = view.emplace<LibrarySidebar>();
        sidebar->onSelect = [this](Section s) { open(s); };
        sidebar->onCardClick = [this] { if (view.onPreviewClick) view.onPreviewClick(); };
        sidebar->onCardMenu = [this](Point p) { if (view.onMenu) view.onMenu(view.window()->toScreen({p.x, p.y, 0, 0})); };
        sidebar->onCardWheel = [this](int percent) { app.changeVolume(percent); };
        toolbar = view.emplace<Toolbar>(app, host);
        toolbar->onMenu = [this](RECT beside) { if (view.onMenu) view.onMenu(beside); };
        search = toolbar->search();
        path = view.emplace<PathBar>();
        path->onOpen = [this](size_t depth) { goUpTo(depth); };
        search->onChange = [this](const std::wstring&) { filterChanged(); };
        repeatWord = view.emplace<Label>(L"Repeat", TextStyle::Small, theme::textQuiet, Align::Right);
        repeat = view.emplace<Segments>(std::vector<std::wstring>{L"Off", L"One", L"All"});       // in the order of RepeatMode
        repeat->setTooltip(L"Nothing, this file or the whole playlist again (R)");
        repeat->onSelect = [this](int mode) { app.setRepeat(static_cast<RepeatMode>(mode)); };
        dropArea = view.emplace<DropArea>([this] { runCommand(Cmd::OpenFiles, app, host); });
        notice = view.emplace<LibraryNotice>();
        list = view.emplace<LibraryList>();
        list->model = &playlist;
        list->onPress = [this] { search->setFocused(false); };
        list->describe = [this](size_t row) { return rows().tooltip(row, list->rowBounds(row)); };
        list->onActivate = [this](size_t row) { activate(row); };
        list->onDelete = [this](std::vector<size_t> rows) { remove(std::move(rows)); };
        list->onReorder = [this](std::vector<size_t> rows, size_t before) { app.moveItems(std::move(rows), before); };
        list->onContextMenu = [this](std::vector<size_t> rows, POINT at) { contextMenu(std::move(rows), at); };
        path->setPath({sectionName(section)});
        reloadPlaylist();
    }

    LibraryView& view;
    App& app;
    CommandHost& host;
    LibrarySidebar* sidebar; Toolbar* toolbar; PathBar* path; Label* repeatWord; Segments* repeat;
    SearchField* search; DropArea* dropArea; LibraryNotice* notice; LibraryList* list;
    LibraryLayout parts;                                              // where they lie, from the view's corner
    bool maximized = false;

    PlaylistRows playlist;
    std::vector<uint32_t> playlistIds;                                // of the rows on show, to keep the selection on its files
    struct Mark { uint32_t file = 0; double duration = -1; bool operator==(const Mark&) const = default; } mark;      // what runs, 0 = nothing
    FolderRows folder;
    FolderReader reader;

    Section section = Section::Playlist;
    std::wstring root;                                                // of the section
    std::vector<std::wstring> below;                                  // subfolders entered
    std::wstring cameFrom;                                            // selected again after going up
    bool reading = false, slow = false;                               // the list keeps its rows until the answer comes or takes too long
    bool framed = false;                                              // dragged files go to the end of the playlist
    bool searchWasFocused = false;
    LibrarySidebar::Running kind = LibrarySidebar::Running::Nothing;

    // The list follows the section with a short delay, so its own actions go by its rows.
    bool showsPlaylist() const { return list->model == &playlist; }
    LibraryRows& rows() { return showsPlaylist() ? static_cast<LibraryRows&>(playlist) : folder; }

    Rect placed(Rect r) const { return {view.bounds_.x + r.x, view.bounds_.y + r.y, r.w, r.h}; }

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
        path->setDetail(folder.summary());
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
        } else {
            list->invalidate();                                       // a length or a warning sign may be new
        }
        if (section == Section::Playlist) path->setDetail(playlist.summary());
        arrange();
    }

    void playbackChanged() {
        sidebar->setRunning(running(), app.title());
        const size_t current = app.playlist().current();
        const Mark now = current == Playlist::npos ? Mark{} : Mark{app.playlist().at(current).id, app.playlist().at(current).duration};
        if (now == mark) return;
        const bool started = std::exchange(mark, now).file != now.file;
        if (section == Section::Playlist) path->setDetail(playlist.summary());
        if (!showsPlaylist()) return;
        list->invalidate();
        if (started) revealCurrent();
    }

    // Also while the next file opens: the last picture stays until then, and so does its kind.
    LibrarySidebar::Running running() {
        using Running = LibrarySidebar::Running;
        const PlayerState& player = app.player();
        const bool opening = !player.loaded && !app.stopped();
        return kind = player.hasVideo ? Running::Video : player.loaded || (opening && kind == Running::Sound) ? Running::Sound : Running::Nothing;
    }

    void positionChanged() {                                          // repaints its place in the running row, and only when it looks different
        if (!playlist.setPosition(app.player().loaded ? app.displayPosition() : 0, view.window()->scale()) || !showsPlaylist() || !list->visible()) return;
        const std::optional<size_t> row = playlist.rowOf(app.playlist().current());
        const Rect body = row ? list->rowBounds(*row) : Rect{}, area = list->bounds();
        if (body.bottom() > area.y && body.y < area.bottom()) list->invalidate(PlaylistRows::progressBounds(body));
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
        dropArea->setVisible(empty);
        notice->setVisible(text.has_value());
        list->setVisible(!empty && !text);
        list->reorderable = showsPlaylist() && !playlist.filtered();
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

LibraryView::LibraryView(App& app, CommandHost& host) : impl_(std::make_unique<Impl>(*this, app, host)) {}
LibraryView::~LibraryView() = default;

void LibraryView::refresh(uint32_t changes) {
    Impl& d = *impl_;
    if (changes & kPlaylist) {
        d.sidebar->setCount(d.app.playlist().size());
        if (d.showsPlaylist()) d.reloadPlaylist();
    }
    if (changes & (kPlaylist | kCurrent | kPlayback)) d.playbackChanged();
    if (changes & (kPosition | kCurrent | kPlayback)) d.positionChanged();
    if (changes & kRepeat) d.repeat->select(static_cast<int>(d.app.playlist().repeat()));
    d.toolbar->refresh(changes);
}

void LibraryView::revealCurrent() { if (impl_->showsPlaylist()) impl_->revealCurrent(); }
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

Rect LibraryView::footerSlot() const {
    const Rect footer = impl_->placed(impl_->parts.footer);
    return {footer.x + kEdge, footer.y - kEdge, footer.w - 2 * kEdge, footer.h};           // its first line is that of the sheet
}

CaptionButtons* LibraryView::captions() const { return impl_->toolbar->captions(); }
bool LibraryView::isDragArea(Point p) const {
    const Rect line = impl_->toolbar->bounds(), above{line.x, bounds_.y, bounds_.right() - line.x, line.bottom() - bounds_.y};
    return impl_->sidebar->isHead(p) || (above.contains(p) && impl_->toolbar->isEmpty(p));
}
void LibraryView::setUpdate(std::wstring text, std::wstring tooltip) { impl_->toolbar->setUpdate(std::move(text), std::move(tooltip)); }

void LibraryView::setMaximized(bool maximized) {
    if (maximized == impl_->maximized) return;
    impl_->maximized = maximized;
    captions()->setMaximized(maximized);
    layout();
}

void LibraryView::places(const PlaceSink& sink) const {
    const Impl& d = *impl_;
    if (!visible()) return;
    d.sidebar->places(sink);
    d.toolbar->places(sink);
    sink("title", d.path->titleBounds());
    if (const Rect back = d.path->backBounds(); back.w > 0) sink("pathback", back);
    constexpr const char* modes[] = {"repeat0", "repeat1", "repeat2"};
    for (int i = 0; i < 3; ++i) sink(modes[i], d.repeat->segmentBounds(i));
    if (!d.list->visible()) return;
    sink("list", d.list->bounds());
    if (const Rect row = d.list->rowBounds(0); row.y >= d.list->bounds().y) sink("row0", row);
}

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
    captions()->setActive(active);
    if (!active) d.searchWasFocused = d.search->focused();
    d.search->setFocused(active && d.searchWasFocused);
}

void LibraryView::layout() {
    Impl& d = *impl_;
    d.parts = libraryLayout({bounds_.w, bounds_.h}, d.maximized);
    const LibraryLayout& l = d.parts;
    d.sidebar->setBounds(d.placed({0, 0, l.sheet.x, bounds_.h}));
    d.toolbar->setBounds(d.placed(l.toolbar));
    d.toolbar->setCaptions(d.placed(l.captions));

    const Rect title = d.placed(l.titleBlock);
    const float modes = d.repeat->preferredWidth(), left = title.right() - kRepeatRight - modes;
    d.repeat->setBounds({left, title.y + kRepeatTop, modes, Segments::kHeight});
    d.repeatWord->setBounds({left - kRepeatGap - kRepeatWord, title.y + kRepeatTop, kRepeatWord, Segments::kHeight});
    d.path->setBounds({title.x + kEdge, title.y + kEdge, d.repeatWord->bounds().x - title.x - kEdge, title.h - kEdge});

    const Rect list = d.placed(l.list), within{list.x + kEdge, list.y, list.w - 2 * kEdge, std::max(0.0f, list.h - kListBelow)};     // a lit row stays off the line
    for (Widget* w : std::initializer_list<Widget*>{d.dropArea, d.notice, d.list}) w->setBounds(within);
}

void LibraryView::paint(Painter& p) {
    const Impl& d = *impl_;
    const Rect sheet = d.placed(d.parts.sheet), inner = sheet.inset(kEdge, kEdge), toolbar = d.placed(d.parts.toolbar), footer = d.placed(d.parts.footer);
    constexpr float radius = theme::sheetRadius, tail = radius + 3;       // of a gradient, below the clip: only the outer corners are round
    p.pushClip(bounds_);
    p.fill(bounds_, theme::window);
    drawGlows(p, window()->size());
    p.popClip();
    p.fillRounded(sheet, radius, theme::sheet);
    p.pushClip({inner.x, inner.y, inner.w, theme::toolbar});
    p.gradient({inner.x, inner.y, inner.w, theme::toolbar + tail}, radius - kEdge, theme::sheetTop, theme::sheet);
    p.popClip();
    p.pushClip({inner.x, footer.y - kEdge, inner.w, theme::footer});
    p.gradient({inner.x, footer.y - kEdge - tail, inner.w, theme::footer + tail}, radius - kEdge, theme::sheet, theme::sheetBottom);
    p.popClip();
    p.line({inner.x, toolbar.bottom() + 0.5f}, {inner.right(), toolbar.bottom() + 0.5f}, theme::hairline);
    p.line({inner.x, footer.y - 0.5f}, {inner.right(), footer.y - 0.5f}, theme::hairlineStrong);
    p.strokeRounded(sheet, radius, theme::sheetEdge);
}

void LibraryView::paintOver(Painter& p) {
    const Impl& d = *impl_;
    if (!d.framed) return;
    const Rect list = d.list->bounds();                                   // 2 away from the rows, on all sides
    p.strokeRounded({list.x + 2, list.y - 4, list.w - 4, list.h + 4}, theme::rowRadius + 4, theme::drop, 2);
}

void LibraryView::onTimer() {
    stopTimer();
    impl_->slow = impl_->reading;
    impl_->arrange();
}

}  // namespace atom
