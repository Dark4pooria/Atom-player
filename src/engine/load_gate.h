// Second line of defence: the engine may only open what the player asked for. Before it opens anything the engine
// waits for handle(), so an entry that a media file smuggled in is stopped before a single byte is read.
#pragma once
#include <cstdint>
#include <vector>
#include "engine/mpv_api.h"

namespace atom {

class LoadGate {
public:
    static constexpr uint64_t kTag = uint64_t{0xA7} << 56;      // reply ids used here: this byte on top

    bool install(const MpvApi&, mpv_handle*);
    void expect(int64_t entry);                                 // playlist_entry_id from the reply to "loadfile"
    // For every engine event. True: the engine wanted to open something else and was told to stop.
    bool handle(const mpv_event&, const MpvApi&, mpv_handle*);

private:
    std::vector<int64_t> expected_;
    int64_t starting_ = 0;
};

}  // namespace atom
