#include "core/playlist.h"

#include <algorithm>
#include <iterator>

#include "core/format.h"

namespace atom {

namespace {

std::wstring fileName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos || slash + 1 == path.size() ? path : path.substr(slash + 1);
}

// Sorted, unique and in range.
void normalize(std::vector<size_t>& indices, size_t size) {
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    indices.erase(std::lower_bound(indices.begin(), indices.end(), size), indices.end());
}

}  // namespace

size_t Playlist::add(const std::vector<std::wstring>& paths, size_t at) {
    if (paths.empty()) return npos;
    at = std::min(at, items_.size());
    std::vector<MediaItem> added;
    added.reserve(paths.size());
    for (const std::wstring& path : paths) added.push_back({.id = nextId_++, .path = path, .title = displayName(fileName(path))});
    items_.insert(items_.begin() + at, std::make_move_iterator(added.begin()), std::make_move_iterator(added.end()));
    if (current_ != npos && at <= current_) current_ += paths.size();
    return at;
}

Playlist::RemoveResult Playlist::remove(std::vector<size_t> indices) {
    normalize(indices, items_.size());
    if (indices.empty()) return {};

    RemoveResult result;
    if (current_ != npos) {
        const auto found = std::lower_bound(indices.begin(), indices.end(), current_);
        const size_t shifted = current_ - static_cast<size_t>(found - indices.begin());
        result.currentRemoved = found != indices.end() && *found == current_;
        if (result.currentRemoved && shifted < items_.size() - indices.size()) result.replacement = shifted;
        current_ = result.currentRemoved ? npos : shifted;
    }

    std::vector<MediaItem> kept;
    kept.reserve(items_.size() - indices.size());
    for (size_t i = 0, next = 0; i < items_.size(); ++i) {
        if (next < indices.size() && indices[next] == i) ++next;
        else kept.push_back(std::move(items_[i]));
    }
    items_ = std::move(kept);
    return result;
}

size_t Playlist::move(std::vector<size_t> indices, size_t before) {
    normalize(indices, items_.size());
    if (indices.empty()) return npos;
    before = std::min(before, items_.size());
    const uint32_t currentId = current_ == npos ? 0 : items_[current_].id;

    std::vector<MediaItem> moved, reordered;
    moved.reserve(indices.size());
    reordered.reserve(items_.size());
    for (size_t i : indices) moved.push_back(std::move(items_[i]));
    const size_t firstMoved = before - static_cast<size_t>(std::lower_bound(indices.begin(), indices.end(), before) - indices.begin());
    for (size_t i = 0, next = 0; i < items_.size(); ++i) {
        if (next < indices.size() && indices[next] == i) ++next;
        else reordered.push_back(std::move(items_[i]));
    }
    reordered.insert(reordered.begin() + firstMoved, std::make_move_iterator(moved.begin()), std::make_move_iterator(moved.end()));
    items_ = std::move(reordered);
    current_ = currentId ? indexOf(currentId) : npos;
    return firstMoved;
}

void Playlist::clear() {
    items_.clear();
    current_ = npos;
}

size_t Playlist::indexOf(uint32_t id) const {
    const auto it = std::find_if(items_.begin(), items_.end(), [id](const MediaItem& item) { return item.id == id; });
    return it == items_.end() ? npos : static_cast<size_t>(it - items_.begin());
}

bool Playlist::setCurrent(size_t index) {
    if (index != npos && index >= items_.size()) return false;
    current_ = index;
    return true;
}

void Playlist::setDuration(uint32_t id, double seconds) {
    if (const size_t i = indexOf(id); i != npos) items_[i].duration = seconds;
}

void Playlist::setTitle(uint32_t id, std::wstring title) {
    if (const size_t i = indexOf(id); i != npos) items_[i].title = std::move(title);
}

void Playlist::setFailed(uint32_t id, bool failed, std::wstring reason) {
    const size_t i = indexOf(id);
    if (i == npos) return;
    items_[i].failed = failed;
    items_[i].failure = std::move(reason);
}

RepeatMode Playlist::nextMode(RepeatMode m) {
    switch (m) {
        case RepeatMode::Off: return RepeatMode::One;
        case RepeatMode::One: return RepeatMode::All;
        default: return RepeatMode::Off;
    }
}

std::optional<size_t> Playlist::nextAfterEnd() const {
    if (current_ == npos) return std::nullopt;
    if (repeat_ == RepeatMode::One) return items_[current_].failed ? std::nullopt : std::optional(current_);
    return nextForUser();
}

std::optional<size_t> Playlist::nextForUser() const {
    if (current_ == npos) return first();
    for (size_t i = current_ + 1; i < items_.size(); ++i)
        if (!items_[i].failed) return i;
    return repeat_ == RepeatMode::All ? first() : std::nullopt;
}

std::optional<size_t> Playlist::previousForUser() const {
    const auto lastPlayableBelow = [this](size_t end) -> std::optional<size_t> {
        while (end-- > 0)
            if (!items_[end].failed) return end;
        return std::nullopt;
    };
    if (current_ != npos)
        if (const auto before = lastPlayableBelow(current_)) return before;
    return repeat_ == RepeatMode::All ? lastPlayableBelow(items_.size()) : std::nullopt;
}

std::optional<size_t> Playlist::first() const {
    for (size_t i = 0; i < items_.size(); ++i)
        if (!items_[i].failed) return i;
    return std::nullopt;
}

}  // namespace atom
