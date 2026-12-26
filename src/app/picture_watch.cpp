#include "app/picture_watch.h"

#include <dxgi1_3.h>

#include <algorithm>
#include <utility>

namespace atom {
namespace {

using Microsoft::WRL::ComPtr;

constexpr ULONGLONG kLongestMs = 2000;                      // until the size is there: the engine may be opening a file
constexpr ULONGLONG kNextFrameMs = 150;                     // and then the frame. If none comes, it was there before we looked
constexpr ULONGLONG kSettledMs = 300;                       // since the beginning, also when the frame is there: an earlier wish may still be on its way

// 1 ms. Between the new buffers and the first frame in them there is nearly all the time of one frame.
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

bool same(SIZE a, SIZE b) { return a.cx == b.cx && a.cy == b.cy; }

UINT frames(IDXGISwapChain* chain) {
    UINT count = 0;
    chain->GetLastPresentCount(&count);
    return count;
}

SIZE sizeOf(IDXGISwapChain* chain) {
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(chain->GetDesc(&desc))) return {};
    return {static_cast<LONG>(desc.BufferDesc.Width), static_cast<LONG>(desc.BufferDesc.Height)};
}

void setMatrix(IDXGISwapChain* chain, const ui::Fit& fit) {
    const DXGI_MATRIX_3X2_F matrix{fit.sx, 0, 0, fit.sy, fit.x, fit.y};
    ComPtr<IDXGISwapChain2> two;
    if (SUCCEEDED(chain->QueryInterface(IID_PPV_ARGS(&two)))) two->SetMatrixTransform(&matrix);
}

}  // namespace

ui::Fit FilmPlace::of(SIZE frame) const {
    const SIZE room{px.right - px.left, px.bottom - px.top};
    if (frame.cx <= 0 || frame.cy <= 0 || room.cx <= 0 || room.cy <= 0) return {1, 1, static_cast<float>(px.left), static_cast<float>(px.top)};
    const float shape = aspect > 0 ? aspect : static_cast<float>(frame.cx) / frame.cy;
    const auto filmWidth = [shape](SIZE s) { return std::min(static_cast<float>(s.cx), s.cy * shape); };
    const float scale = same(frame, room) ? 1 : filmWidth(room) / filmWidth(frame);
    return {scale, scale, px.left + (room.cx - scale * frame.cx) / 2, px.top + (room.cy - scale * frame.cy) / 2};
}

// From the next Present on. Holds for every one after it.
void PictureWatch::prepare(SIZE size) {
    const ui::Fit fit = wish_.place.of(size).then(wish_.placed.back());
    setMatrix(chain_.Get(), fit);
    const std::lock_guard hold(lock_);
    next_ = fit;
}

void PictureWatch::begin(IDXGISwapChain* chain, SIZE size, const FilmPlace& place, const ui::Fit& placed, const Frame& shown, bool playing, HWND tell, UINT message) {
    if (chain == chain_.Get() && same(size, wish_.size) && place == wish_.place && placed == wish_.placed) return;
    end();
    chain_ = chain;
    frame_ = shown;
    wish_ = {size, place, placed, tell, message};
    // A paused film shows just one frame in the new size, and at once: its matrix has to be there before the size is. While it plays, a
    // frame in the old one comes in between.
    const SIZE now = sizeOf(chain), next = playing ? now : size;
    const UINT before = frames(chain);
    prepare(next);
    thread_ = std::jthread([this, next, old = playing ? SIZE{} : now, before](std::stop_token stop) { follow(stop, next, old, before); });
}

// `next`: the matrix is meant for frames of this size. `old`: no more of this size are expected.
void PictureWatch::follow(const std::stop_token& stop, SIZE next, SIZE old, UINT before) {
    IDXGISwapChain* const chain = chain_.Get();
    const SIZE wanted = wish_.size;
    const WPARAM number = number_;
    const Step step;
    const ULONGLONG begin = GetTickCount64();
    ULONGLONG since = begin;
    bool there = false;
    for (ULONGLONG t = begin; !stop.stop_requested() && t - begin < (there ? kSettledMs : kLongestMs); step.wait(), t = GetTickCount64()) {
        const SIZE now = sizeOf(chain);
        if (!same(now, next) && !same(now, old)) {
            before = frames(chain);
            prepare(now);
            next = now;
            since = t;
        }
        if (!same(now, next)) since = t;
        if (!same(now, next) || (frames(chain) == before && t - since < kNextFrameMs)) continue;
        {
            const std::lock_guard hold(lock_);
            frame_ = {now, next_};
        }
        if (same(now, wanted) && !std::exchange(there, true)) PostMessageW(wish_.tell, wish_.message, number, 0);
    }
}

PictureWatch::Frame PictureWatch::frame() const {
    const std::lock_guard hold(lock_);
    return frame_;
}

void PictureWatch::end() {
    ++number_;
    thread_ = {};                                           // asks it to stop and waits: a millisecond
    if (chain_ && !(next_ == frame_.matrix)) setMatrix(chain_.Get(), frame_.matrix);
    next_ = frame_.matrix;
    chain_ = nullptr;
    wish_ = {};
}

}  // namespace atom
