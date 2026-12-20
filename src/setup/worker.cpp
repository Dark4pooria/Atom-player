#include "setup/worker.h"

namespace atom::setup {

void Worker::start(HWND window, UINT message, Work work) {
    stop();
    window_ = window;
    message_ = message;
    cancelled_ = false;
    state_ = {};
    posted_ = false;
    thread_ = std::thread([this, work = std::move(work)] { run(work); });
}

void Worker::stop() {
    cancel();
    if (thread_.joinable()) thread_.join();
}

void Worker::run(const Work& work) {
    std::wstring error;
    const bool succeeded = work([this](double fraction, const std::wstring& what) {
        tell([&](State& s) { s.fraction = fraction; s.what = what; });
        return !cancelled_;
    }, error);
    tell([&](State& s) { s.finished = true; s.succeeded = succeeded; s.error = error; });
}

void Worker::tell(const std::function<void(State&)>& change) {
    const std::lock_guard lock(mutex_);
    change(state_);
    if (!posted_) posted_ = PostMessageW(window_, message_, 0, 0) != FALSE;
}

Worker::State Worker::news() {
    const std::lock_guard lock(mutex_);
    posted_ = false;
    return state_;
}

}  // namespace atom::setup
