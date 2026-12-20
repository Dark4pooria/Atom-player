// What the library's list shows: the playlist or one folder, both narrowed by the search text.
#pragma once
#include <string>
#include <vector>
#include "app/folder_reader.h"
#include "core/playlist.h"
#include "ui/widgets.h"

namespace atom {

// The two columns, shared by the rows and the heading above them.
ui::Rect nameColumn(ui::Rect row);
ui::Rect detailColumn(ui::Rect row);

class LibraryRows : public ui::ListView::Model {
public:
    size_t count() const override { return filtered_ ? shown_.size() : all(); }
    size_t source(size_t row) const { return filtered_ ? shown_[row] : row; }   // place in the playlist or folder
    std::vector<size_t> sources(std::vector<size_t> rows) const;
    bool filtered() const { return filtered_; }
    void filter(const std::wstring& query);                                     // call again when the source has changed
    virtual size_t all() const = 0;
    virtual const std::wstring& name(size_t source) const = 0;
    virtual std::wstring problem(size_t) const { return {}; }                   // why the file at this source is dimmed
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
    std::vector<uint32_t> ids() const;                                          // of the rows, to recognise them after a change
    void paintRow(ui::Painter&, size_t row, ui::Rect, bool selected, bool hovered) override;
private:
    const Playlist& playlist_;
};

class FolderRows : public LibraryRows {
public:
    FolderListing listing;
    size_t all() const override { return listing.entries.size(); }
    const std::wstring& name(size_t source) const override { return listing.entries[source].name; }
    void paintRow(ui::Painter&, size_t row, ui::Rect, bool selected, bool hovered) override;
};

}  // namespace atom
