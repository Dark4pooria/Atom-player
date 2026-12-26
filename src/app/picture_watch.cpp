#include "app/picture_watch.h"

#include <dxgi1_3.h>

#include <algorithm>
#include <utility>

namespace atom {
namespace {

using Microsoft::WRL::ComPtr;

constexpr ULONGLONG kLongestMs = 2000;                      // until the size is there: the engine may be opening a file. Later since the last new size
constexpr ULONGLONG kNextFrameMs = 500;                     // and then the frame. If none comes, it was there before we looked
constexpr ULONGLONG kKeenMs = 250;
// An earlier wish may still be on its way when the frame is there. The engine looks for a new size after each frame.
constexpr ULONGLONG kSettledMs = 300;
constexpr UINT kSettledFrames = 2;
constexpr float kFar = 100;

// When the film leaves it the time, the engine shows a frame right after it has made the new buffers, as fast as it can draw one. So for
// a moment we look all the time, and then every millisecond.
class Step {
public:
    Step() : timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}
    ~Step() { if (timer_) CloseHandle(timer_); }
    Step(const Step&) = delete;
    Step& operator=(const Step&) = delete;
    void wait() const {
        if (GetTickCount64() - begin_ < kKeenMs) {
            if (!SwitchToThread()) for (int i = 0; i < 100; ++i) YieldProcessor();
            return;
        }
        const LARGE_INTEGER in{.QuadPart = -10'000};
        if (timer_ && SetWaitableTimer(timer_, &in, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer_, 100);
        else Sleep(1);
    }
private:
    const HANDLE timer_;
    const ULONGLONG begin_ = GetTickCount64();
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

// From the next Present on, and for every one after it.
void PictureWatch::prepare(const ui::Fit& fit) {
    setMatrix(chain_.Get(), fit);
    const std::lock_guard hold(lock_);
    next_ = fit;
}

bool PictureWatch::show(const Frame& now) {
    const std::lock_guard hold(lock_);
    return !(std::exchange(frame_, now) == now);
}

// Each change multiplies its scale into the matrix, mostly there and back. Before that gets inexact it starts again: then our own tree
// has to follow the frame, a picture later.
ui::Fit PictureWatch::matrixFor(SIZE size) const {
    const ui::Fit fit = wish_.place.of(size).then(wish_.placed.back());
    return fit.sx > 1 / kFar && fit.sx < kFar ? fit : ui::Fit{};
}

void PictureWatch::begin(IDXGISwapChain* chain, SIZE size, const FilmPlace& place, const ui::Fit& placed, const Frame& shown, bool playing, HWND tell, UINT message) {
    if (chain == chain_.Get() && same(size, wish_.size) && place == wish_.place && placed == wish_.placed) return;
    stop();                                                 // not end(): the matrix stays until the new one, for a frame may come any moment
    chain_ = chain;
    frame_ = shown;
    wish_ = {size, place, placed, tell, message};
    // A paused film shows just one frame in the new size, and at once: its matrix has to be there before the size is. While it plays, a
    // frame in the old one comes in between.
    const SIZE now = sizeOf(chain), next = playing ? now : size;
    const UINT before = frames(chain);
    prepare(matrixFor(next));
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
    for (ULONGLONG t = begin; !stop.stop_requested() && t - (there ? since : begin) < kLongestMs; step.wait(), t = GetTickCount64()) {
        const SIZE now = sizeOf(chain);
        if (!same(now, next) && !same(now, old)) {
            before = frames(chain);
            prepare(matrixFor(now));
            next = now;
            since = t;
        }
        if (!same(now, next)) {
            since = t;
            continue;
        }
        const bool came = frames(chain) != before;
        if (!came && t - since < kNextFrameMs) continue;
        if (!came && !(next_ == frame_.matrix)) prepare(frame_.matrix);         // it came with the old one, and stays if the film does not go on
        const bool other = show({now, next_});
        if (!same(now, wanted)) continue;
        if (!std::exchange(there, true) || other) PostMessageW(wish_.tell, wish_.message, number, 0);
        if (t - begin >= kSettledMs && frames(chain) - before >= kSettledFrames) return;
    }
    if (stop.stop_requested() || same(frame_.size, wanted)) return;
    prepare(frame_.matrix);
    PostMessageW(wish_.tell, wish_.message, number, 0);
}

PictureWatch::Frame PictureWatch::frame() const {
    const std::lock_guard hold(lock_);
    return frame_;
}

void PictureWatch::stop() {
    ++number_;
    thread_ = {};                                           // asks it to stop and waits: a millisecond
}

void PictureWatch::end() {
    stop();
    if (chain_ && !(next_ == frame_.matrix)) prepare(frame_.matrix);
    chain_ = nullptr;
    wish_ = {};
}

}  // namespace atom
