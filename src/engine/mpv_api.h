// The libmpv functions the player uses, taken from the verified engine file (engine_file.h). Nothing links to libmpv.
#pragma once
#include <mpv/client.h>
#include <windows.h>

#include <string_view>

namespace atom {

struct MpvApi {
    decltype(&mpv_client_api_version) client_api_version = nullptr;
    decltype(&mpv_create) create = nullptr;
    decltype(&mpv_initialize) initialize = nullptr;
    decltype(&mpv_terminate_destroy) terminate_destroy = nullptr;
    decltype(&mpv_free) free = nullptr;
    decltype(&mpv_set_option_string) set_option_string = nullptr;
    decltype(&mpv_set_property_string) set_property_string = nullptr;
    decltype(&mpv_get_property_string) get_property_string = nullptr;
    decltype(&mpv_get_property_async) get_property_async = nullptr;
    decltype(&mpv_observe_property) observe_property = nullptr;
    decltype(&mpv_command_async) command_async = nullptr;
    decltype(&mpv_request_event) request_event = nullptr;
    decltype(&mpv_request_log_messages) request_log_messages = nullptr;
    decltype(&mpv_wait_event) wait_event = nullptr;
    decltype(&mpv_set_wakeup_callback) set_wakeup_callback = nullptr;
    decltype(&mpv_hook_add) hook_add = nullptr;
    decltype(&mpv_hook_continue) hook_continue = nullptr;

    bool resolve(HMODULE engine);       // false: a function is missing or the interface is another major version
};

// Readers for mpv_node maps. A missing or differently typed member reads as "", false or the fallback.
const mpv_node* member(const mpv_node& map, std::string_view key);
std::string_view text(const mpv_node& map, std::string_view key);
bool flag(const mpv_node& map, std::string_view key);
double number(const mpv_node& map, std::string_view key, double fallback = 0);

}  // namespace atom
