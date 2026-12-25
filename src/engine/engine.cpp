#include "engine/engine.h"

#include <charconv>
#include <cstdint>
#include <string_view>
#include <utility>

#include "core/format.h"
#include "core/log.h"
#include "core/settings.h"
#include "core/test_switches.h"
#include "engine/engine_file.h"
#include "engine/engine_options.h"
#include "engine/screen.h"

namespace atom {

namespace {

constexpr const wchar_t* kEngineBroken = L"The video engine could not be started. Please reinstall Atom Player.";
constexpr const wchar_t* kNotProtected = L"The video engine cannot be run safely. Please reinstall Atom Player.";

// Known before the engine runs; empty: nothing speaks against Composition.
std::string reasonForWindow(HWND host) {
    if (testSwitch("engine-window")) return "switch";
    return shownInHdr(host) ? "hdr" : "";       // the engine's own window shows HDR as it is
}

}  // namespace

std::wstring engineCacheFolder() { return localDataFolder() + L"\\cache"; }

// A variable can stand in the environment of the whole account. "pcm" writes to disk what an opened file sounds like, so it also takes
// a start with --log, as every other trace of opened files does.
std::string forcedSoundOutput() {
    char value[8];
    const DWORD length = GetEnvironmentVariableA("ATOM_AO", value, sizeof value);
    const std::string_view word(value, length < sizeof value ? length : 0);
    return word == "null" || (word == "pcm" && log::enabled()) ? std::string(word) : std::string();
}

void Bell::ring() {
    if (rung.exchange(true)) return;
    rungAt = std::chrono::steady_clock::now();
    if (!PostMessageW(window, message, 0, 0)) rung = false;
}

void Engine::start(const Setup& setup) {
    if (!api.create) {
        const HMODULE library = loadTrustedEngine(error);
        if (!library) return;
        error = kEngineBroken;
        if (!api.resolve(library)) return;
    }
    if (setup.drawing == Drawing::Composition) {
        std::string why = reasonForWindow(setup.host);
        if (why.empty() && open(Drawing::Composition, setup)) return;
        if (why.empty()) why = "start";
        log::write("drawing", "way=window why=" + why);
    }
    open(Drawing::Window, setup);
}

bool Engine::open(Drawing way, const Setup& setup) {
    error = kEngineBroken;
    if (!(mpv = api.create())) return false;
    drawing = way;
    if (!configure(way, setup)) {
        error = kNotProtected;
    } else if (api.initialize(mpv) >= 0 && (way == Drawing::Window || takeChain())) {
        if (allowOnlyPlainFormats() && gate.install(api, mpv)) {
            setup.prepare(api, mpv);
            return true;
        }
        error = kNotProtected;
    }
    end();
    return false;
}

void Engine::end() {
    chain.Reset();
    device.Reset();
    if (mpv) api.terminate_destroy(std::exchange(mpv, nullptr));
}

// False: a protection could not be switched on.
bool Engine::configure(Drawing way, const Setup& setup) {
    const auto set = [this](const char* name, const std::string& value) { return api.set_option_string(mpv, name, value.c_str()) >= 0; };
    for (const EngineOption& option : requiredOptions())
        if (!set(option.name, option.value)) return false;
    for (const EngineOption& option : engineOptions()) set(option.name, option.value);
    for (const EngineChoice& option : drawingOptions(way, setup.host, setup.size)) set(option.name, option.value);

    set("gpu-shader-cache-dir", toUtf8(engineCacheFolder()));
    if (const std::string output = forcedSoundOutput(); !output.empty()) set("ao", output);
    if (!setup.logFile.empty()) set("log-file", toUtf8(setup.logFile));
    api.request_log_messages(mpv, "error");     // tells why a file could not be opened
    return true;
}

bool Engine::allowOnlyPlainFormats() {
    char* formats = api.get_property_string(mpv, "demuxer-lavf-list");
    if (!formats) return false;
    const std::string strict = strictFormats(formats);
    api.free(formats);
    return api.set_property_string(mpv, "demuxer-lavf-o", strict.c_str()) >= 0;
}

// The engine names its swap chain by a bare address and may free it later without a word, on a thread of its own. Only now, when
// it has an output (force-window=immediate) and nothing has been asked of it, is the address sure to be good. With a reference of
// our own it stays so, whatever the engine does. No later address is ever followed.
bool Engine::takeChain() {
    char* text = api.get_property_string(mpv, "display-swapchain");
    if (!text) return false;
    int64_t address = 0;
    std::from_chars(text, text + strlen(text), address);
    api.free(text);
    chain = reinterpret_cast<IDXGISwapChain*>(address);
    return chain && SUCCEEDED(chain->GetDevice(IID_PPV_ARGS(&device)));
}

}  // namespace atom
