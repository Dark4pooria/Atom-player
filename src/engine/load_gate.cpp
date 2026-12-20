#include "engine/load_gate.h"

namespace atom {

bool LoadGate::install(const MpvApi& api, mpv_handle* mpv) { return api.hook_add(mpv, kTag, "on_load", 0) >= 0; }

void LoadGate::expect(int64_t entry) { expected_.push_back(entry); }

bool LoadGate::handle(const mpv_event& event, const MpvApi& api, mpv_handle* mpv) {
    if (event.event_id == MPV_EVENT_START_FILE) {
        starting_ = static_cast<const mpv_event_start_file*>(event.data)->playlist_entry_id;
        std::erase_if(expected_, [this](int64_t entry) { return entry < starting_; });      // ids only go up
    } else if (event.event_id == MPV_EVENT_HOOK) {
        const uint64_t hook = static_cast<const mpv_event_hook*>(event.data)->id;
        if (!expected_.empty() && expected_.front() == starting_) {
            api.hook_continue(mpv, hook);
            return false;
        }
        // The engine goes on only after it has confirmed the stop.
        const char* stop[] = {"stop", nullptr};
        if (api.command_async(mpv, kTag | hook, stop) >= 0) return true;
    } else if (event.event_id == MPV_EVENT_COMMAND_REPLY && event.reply_userdata >> 56 == kTag >> 56) {
        api.hook_continue(mpv, event.reply_userdata & ~kTag);
    }
    return false;
}

}  // namespace atom
