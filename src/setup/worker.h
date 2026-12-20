// Runs an install or uninstall on its own thread. The window gets a posted message when there is news, never more than one at a time.
#pragma once
#include <windows.h>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include "setup/install_steps.h"

namespace atom::setup {

class Worker {
public:
    using Work = std::function<bool(const Progress&, std::wstring& error)>;
    struct State { double fraction = 0; std::wstring what, error; bool finished = false, succeeded = false; };

    ~Worker() { stop(); }
    void start(HWND window, UINT message, Work);
    void cancel() { cancelled_ = true; }                   // returns at once; the work puts everything back and then finishes
    bool cancelled() const { return cancelled_; }
    void stop();                                           // cancels and waits
    State news();                                          // call when the message arrives
private:
    void run(const Work&);
    void tell(const std::function<void(State&)>& change);

    HWND window_ = nullptr;
    UINT message_ = 0;
    std::atomic<bool> cancelled_ = false;
    std::mutex mutex_;                                     // guards the two below
    State state_;
    bool posted_ = false;
    std::thread thread_;
};

}  // namespace atom::setup
