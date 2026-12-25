// What the library's list shows: the playlist or one folder, both narrowed by the search text.
#pragma once
#include <optional>
#include <string>
#include <vector>
#include "app/folder_reader.h"
#include "core/playlist.h"
#include "ui/widgets.h"

namespace atom {

std::wstring filesText(size_t count);                                           // "1 file", "8 files"
std::wstring roughLength(double seconds);                                       // "40 s", "25 min", "1 hour", "2.5 hours"

class LibraryRows : public ui::ListView::Model {
public:
    size_t count() const override { return filtered_ ? shown_.size() : all(); }
    size_t source(size_t row) const { return filtered_ ? shown_[row] : row; }   // place in the playlist or folder
    std::vector<size_t> sources(std::vector<size_t> rows) const;
    std::optional<size_t> rowOf(size_t source) const;                           // nothing: not on show
    bool filtered() const { return filtered_; }
    void filter(const std::wstring& query);                                     // call again when the source has changed
    std::wstring tooltip(size_t row, ui::Rect body) const;                      // why it cannot be played, or the name when it is cut
    virtual size_t all() const = 0;
    virtual const std::wstring& name(size_t source) const = 0;
    virtual std::wstring problem(size_t) const { return {}; }                   // why the file at this source is dimmed
    virtual std::wstring summary() const = 0;                                   // how much all of it is, for the title
protected:
    virtual ui::Rect nameBounds(size_t row, ui::Rect body) const = 0;
private:
    bool filtered_ = false;
    std::vector<size_t> shown_;
};

class PlaylistRows : public LibraryRows {
public:
    explicit PlaylistRows(const Playlist& playlist) : playlist_(playlist) {}
    size_t all() const override { return playlist_.size(); }
    const std::wstring& name(size_t source) const override { return playlist_.at(source).title; }
    std::wstring problem(size_t source) const override;
    std::wstring summary() const override;
    std::vector<uint32_t> ids() const;                                          // of the rows, to recognise them after a change
    bool current(size_t row) const override { return source(row) == playlist_.current(); }
    void paintRow(ui::Painter&, size_t row, ui::Rect, bool selected, bool hovered) override;
    // How far the running file is. Its row tells it where there is room.
    bool setPosition(double seconds, float scale);                              // true: the row looks different now
    static ui::Rect progressBounds(ui::Rect body);                              // empty without room
private:
    ui::Rect nameBounds(size_t row, ui::Rect body) const override;
    double length() const;                                                      // of the running file, -1 = unknown
    double done() const;                                                        // the part of it that has run
    const Playlist& playlist_;
    double position_ = 0;
    long long shownSecond_ = 0, shownPixel_ = 0;
};

class FolderRows : public LibraryRows {
public:
    FolderListing listing;
    size_t all() const override { return listing.entries.size(); }
    const std::wstring& name(size_t source) const override { return listing.entries[source].name; }
    std::wstring summary() const override;
    void paintRow(ui::Painter&, size_t row, ui::Rect, bool selected, bool hovered) override;
private:
    ui::Rect nameBounds(size_t row, ui::Rect body) const override;
};

class LibraryList : public ui::ListView {
public:
    std::function<void()> onPress;
    std::function<std::wstring(size_t row)> describe;                           // tooltip
    bool onMouseDown(const ui::MouseEvent&) override;
    std::wstring tooltipAt(ui::Point) const override;
private:
    std::optional<size_t> rowAt(ui::Point) const;
};

}  // namespace atom
