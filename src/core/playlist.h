// In-memory playlist. Never persisted. UI-thread only. No Windows headers.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace atom {

enum class RepeatMode { Off, One, All };

struct MediaItem {
    uint32_t id = 0;            // stable for the item's lifetime, never reused
    std::wstring path;
    std::wstring title;         // file name until the engine reports a better one
    double duration = -1.0;     // seconds, -1 = unknown
    bool failed = false;        // could not be opened
    std::wstring failure;       // why, in plain words
};

class Playlist {
public:
    static constexpr size_t npos = static_cast<size_t>(-1);

    // Inserts before `at` (npos = append). Returns index of the first inserted item, npos if none.
    size_t add(const std::vector<std::wstring>& paths, size_t at = npos);

    struct RemoveResult {
        bool currentRemoved = false;
        size_t replacement = npos;   // item that now sits where the current one was, npos if none follows
    };
    // Indices may be unsorted, duplicated or out of range (ignored).
    // If the current item is removed, current() becomes npos.
    RemoveResult remove(std::vector<size_t> indices);

    // Moves the given items, keeping their relative order, so they end up before the item that was at `before`
    // (before == size() = end). current() keeps following its item. Returns new index of the first moved item.
    size_t move(std::vector<size_t> indices, size_t before);

    void clear();
    size_t size() const { return items_.size(); }
    bool empty() const { return items_.empty(); }
    const MediaItem& at(size_t i) const { return items_.at(i); }
    size_t indexOf(uint32_t id) const;

    size_t current() const { return current_; }
    bool setCurrent(size_t index);          // npos allowed
    void setDuration(uint32_t id, double seconds);
    void setTitle(uint32_t id, std::wstring title);
    void setFailed(uint32_t id, bool failed, std::wstring reason = {});

    RepeatMode repeat() const { return repeat_; }
    void setRepeat(RepeatMode m) { repeat_ = m; }
    static RepeatMode nextMode(RepeatMode m);   // Off -> One -> All -> Off

    // What plays after the current file ends by itself. Skips failed items. nullopt = stop.
    // One: the same item (nullopt if it failed). Off: following item. All: wraps; nullopt only if every item failed.
    std::optional<size_t> nextAfterEnd() const;
    // Next / previous buttons. One behaves like Off. All wraps. nullopt = nothing to go to.
    // Without a current item, next is the first playable one.
    std::optional<size_t> nextForUser() const;
    std::optional<size_t> previousForUser() const;
    // First playable item, for Play on a stopped player.
    std::optional<size_t> first() const;

private:
    std::vector<MediaItem> items_;
    size_t current_ = npos;
    uint32_t nextId_ = 1;
    RepeatMode repeat_ = RepeatMode::Off;
};

}  // namespace atom
