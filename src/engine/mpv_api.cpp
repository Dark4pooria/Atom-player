#include "engine/mpv_api.h"

namespace atom {

namespace {

template <class Function>
bool find(HMODULE engine, const char* name, Function& out) {
    out = reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(engine, name)));
    return out != nullptr;
}

}  // namespace

bool MpvApi::resolve(HMODULE engine) {
    return find(engine, "mpv_client_api_version", client_api_version) && find(engine, "mpv_create", create) &&
           find(engine, "mpv_initialize", initialize) && find(engine, "mpv_terminate_destroy", terminate_destroy) &&
           find(engine, "mpv_free", free) && find(engine, "mpv_set_option_string", set_option_string) &&
           find(engine, "mpv_set_property_string", set_property_string) &&
           find(engine, "mpv_get_property_string", get_property_string) &&
           find(engine, "mpv_get_property_async", get_property_async) && find(engine, "mpv_observe_property", observe_property) &&
           find(engine, "mpv_command_async", command_async) && find(engine, "mpv_request_event", request_event) &&
           find(engine, "mpv_request_log_messages", request_log_messages) && find(engine, "mpv_wait_event", wait_event) &&
           find(engine, "mpv_set_wakeup_callback", set_wakeup_callback) && find(engine, "mpv_hook_add", hook_add) &&
           find(engine, "mpv_hook_continue", hook_continue) &&
           client_api_version() >> 16 == MPV_CLIENT_API_VERSION >> 16;
}

const mpv_node* member(const mpv_node& map, std::string_view key) {
    if (map.format != MPV_FORMAT_NODE_MAP) return nullptr;
    for (int i = 0; i < map.u.list->num; ++i)
        if (key == map.u.list->keys[i]) return &map.u.list->values[i];
    return nullptr;
}

std::string_view text(const mpv_node& map, std::string_view key) {
    const mpv_node* value = member(map, key);
    return value && value->format == MPV_FORMAT_STRING ? value->u.string : std::string_view{};
}

bool flag(const mpv_node& map, std::string_view key) {
    const mpv_node* value = member(map, key);
    return value && value->format == MPV_FORMAT_FLAG && value->u.flag;
}

double number(const mpv_node& map, std::string_view key, double fallback) {
    const mpv_node* value = member(map, key);
    if (!value) return fallback;
    if (value->format == MPV_FORMAT_INT64) return static_cast<double>(value->u.int64);
    return value->format == MPV_FORMAT_DOUBLE ? value->u.double_ : fallback;
}

}  // namespace atom
