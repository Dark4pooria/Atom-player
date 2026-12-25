// Tells when the first frame in a new size is on the screen. The engine reports the size as soon as its buffers have it, but the frame
// comes with the film, up to a tenth of a second later. Only runs for the moment in which the view changes.
#pragma once
#include <windows.h>
#include <stop_token>
#include <thread>

struct IDXGISwapChain;

namespace atom {

class PictureWatch {
public:
    ~PictureWatch() { end(); }
    // The message comes once, with number() as its WPARAM. LPARAM is 0 if the engine did not get there. Goes on if it is this size already.
    // To be called before the engine is asked for the size.
    void begin(IDXGISwapChain*, SIZE, bool playing, HWND tell, UINT message);
    void end();                                             // lets go of the chain; no message counts any more
    bool running() const { return chain_ != nullptr; }      // until end()
    IDXGISwapChain* chain() const { return chain_; }
    SIZE size() const { return size_; }
    WPARAM number() const { return number_; }
private:
    std::jthread thread_;                                   // holds the chain
    IDXGISwapChain* chain_ = nullptr;
    SIZE size_{};
    WPARAM number_ = 0;
};

}  // namespace atom
