// Follows the engine's swap chain while its frames change their size. A frame in the new size comes with the film, up to a tenth of a
// second after the asking, and the scale of our own tree would reach the screen a picture sooner or later than that frame. So it is the
// chain that scales the new one: its own matrix changes with a Present, in the same picture of the screen as the frame.
// Runs only for the moment in which the view changes.
#pragma once
#include <windows.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>

#include "ui/window.h"

namespace atom {

// How frames of any size lie in a place: the film in them where the film belongs, unbent, with black around it.
struct FilmPlace {
    RECT px{};
    float aspect = 0;                                       // of the film; 0: that of the frame
    ui::Fit of(SIZE frame) const;
    bool operator==(const FilmPlace& o) const { return EqualRect(&px, &o.px) && aspect == o.aspect; }
};

class PictureWatch {
public:
    struct Frame {
        SIZE size{};
        ui::Fit matrix;                                     // of the chain, it came together with the frame
        bool operator==(const Frame& o) const { return size.cx == o.size.cx && size.cy == o.size.cy && matrix == o.matrix; }
    };
    ~PictureWatch() { end(); }

    // The next frames lie as `place` says below `placed`, the scale of our own tree, whatever size they have. `shown` is the last one.
    // To be called before the engine is asked for `size`. The message comes with the first frame in that size, again if one comes with another
    // matrix, or when there is none for long: then frame() is still another one.
    // Goes on if it does all that already.
    void begin(IDXGISwapChain*, SIZE size, const FilmPlace&, const ui::Fit& placed, const Frame& shown, bool playing, HWND tell, UINT message);
    void end();                                             // lets go of the chain; the frames to come are like the last one. No message counts any more
    bool running() const { return chain_ != nullptr; }      // until end()
    Frame frame() const;                                    // on the screen now, also after end()
    WPARAM number() const { return number_; }
private:
    struct Wish { SIZE size{}; FilmPlace place; ui::Fit placed; HWND tell = nullptr; UINT message = 0; };
    void stop();
    void follow(const std::stop_token&, SIZE next, SIZE old, UINT before);
    bool show(const Frame&);                                // is on the screen now. True: another one than before
    ui::Fit matrixFor(SIZE frame) const;
    void prepare(const ui::Fit& matrix);
    mutable std::mutex lock_;                               // for the next two
    Frame frame_;
    ui::Fit next_;                                          // the matrix that comes with the next frame
    Microsoft::WRL::ComPtr<IDXGISwapChain> chain_;
    Wish wish_;                                             // only changes while no thread runs
    WPARAM number_ = 0;
    std::jthread thread_;
};

}  // namespace atom
