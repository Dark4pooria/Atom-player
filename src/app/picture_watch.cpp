#include "app/picture_watch.h"

#include <dxgi.h>
#include <wrl/client.h>

namespace atom {
namespace {

using Chain = Microsoft::WRL::ComPtr<IDXGISwapChain>;

constexpr ULONGLONG kLongestMs = 2000;                      // until the size is there: the engine may be opening a file
constexpr ULONGLONG kNextFrameMs = 150;                     // and then the frame. If none comes, it was there before we looked

// 1 ms, so that the new place mostly reaches the same picture of the screen as the frame.
class Step {
public:
    Step() : timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}
    ~Step() { if (timer_) CloseHandle(timer_); }
    Step(const Step&) = delete;
    Step& operator=(const Step&) = delete;
    void wait() const {
        const LARGE_INTEGER in{.QuadPart = -10'000};
        if (timer_ && SetWaitableTimer(timer_, &in, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer_, 100);
        else Sleep(1);
    }
private:
    HANDLE timer_;
};

UINT frames(const Chain& chain) {
    UINT count = 0;
    chain->GetLastPresentCount(&count);
    return count;
}

bool has(const Chain& chain, SIZE size) {
    DXGI_SWAP_CHAIN_DESC desc{};
    return SUCCEEDED(chain->GetDesc(&desc)) && desc.BufferDesc.Width == static_cast<UINT>(size.cx) && desc.BufferDesc.Height == static_cast<UINT>(size.cy);
}

// First the buffers get the size, then a frame comes. While the film plays, the engine shows one more old frame right before the first, so
// only what comes after that counts. Paused there is just the new one, and it may be there before we look: `before` is from before the asking.
bool frameComes(const Chain& chain, SIZE size, UINT before, bool playing, const std::stop_token& stop) {
    const Step step;
    const ULONGLONG begin = GetTickCount64();
    while (!has(chain, size)) {
        if (stop.stop_requested() || GetTickCount64() - begin > kLongestMs) return false;
        step.wait();
    }
    if (playing) before = frames(chain);
    for (const ULONGLONG resized = GetTickCount64(); frames(chain) == before && GetTickCount64() - resized < kNextFrameMs && !stop.stop_requested();) step.wait();
    return true;
}

}  // namespace

void PictureWatch::begin(IDXGISwapChain* chain, SIZE size, bool playing, HWND tell, UINT message) {
    if (chain == chain_ && size.cx == size_.cx && size.cy == size_.cy) return;
    end();
    chain_ = chain;
    size_ = size;
    thread_ = std::jthread([chain = Chain(chain), size, before = frames(Chain(chain)), playing, tell, message, number = number_](std::stop_token stop) {
        const bool there = frameComes(chain, size, before, playing, stop);
        if (!stop.stop_requested()) PostMessageW(tell, message, number, there);
    });
}

void PictureWatch::end() {
    ++number_;
    chain_ = nullptr;
    thread_ = {};                                           // asks it to stop and waits: a millisecond
}

}  // namespace atom
