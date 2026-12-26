// One engine from start to end: the checked file is loaded, protected and set up for one of the two ways of drawing.
#pragma once
#include <d3d11.h>
#include <dxgi.h>
#include <windows.h>
#include <wrl/client.h>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include "engine/drawing.h"
#include "engine/load_gate.h"
#include "engine/mpv_api.h"

namespace atom {

// Tells the window's thread that there is news. Any thread may ring it; it lives as long as the last one that might.
struct Bell {
    HWND window = nullptr;
    UINT message = 0;
    std::atomic<bool> rung{false};              // a message is on its way to the window
    std::atomic<std::chrono::steady_clock::time_point> rungAt{};

    void ring();
};

// Lives as long as the player or the threads that start and stop the engine, whichever ends last.
struct Engine {
    struct Setup {
        Drawing drawing = Drawing::Window;      // what is wanted
        HWND host = nullptr;                    // the engine's window goes in there; else it only tells the monitor
        SIZE size{};                            // of the picture in Composition
        std::wstring logFile;
        std::function<void(const MpvApi&, mpv_handle*)> prepare;       // on the same thread, when the engine runs
    };

    explicit Engine(std::shared_ptr<Bell> bell) : bell(std::move(bell)) {}

    void start(const Setup& setup);             // on a worker thread: takes a fifth of a second
    void end();                                 // not on the window's thread: takes for ever if a hostile file keeps the engine busy

    std::shared_ptr<Bell> bell;
    std::atomic<bool> started{false};           // start() is done with the fields below
    MpvApi api;                                 // may be taken over from an earlier engine
    mpv_handle* mpv = nullptr;                  // null after start(): error says why
    LoadGate gate;
    std::wstring error;
    Drawing drawing = Drawing::Window;          // what it has become
    Microsoft::WRL::ComPtr<IDXGISwapChain> chain;       // in Composition, and the device that it belongs to
    Microsoft::WRL::ComPtr<ID3D11Device> device;

private:
    bool open(Drawing way, const Setup& setup);
    bool configure(Drawing way, const Setup& setup);
    bool allowOnlyPlainFormats();
    bool takeChain();
};

std::wstring engineCacheFolder();
// For tests, a closed list. ATOM_AO=null is silent; pcm, only with --log, writes audiodump.wav into the current folder. Empty: the sound card.
std::string forcedSoundOutput();

}  // namespace atom
