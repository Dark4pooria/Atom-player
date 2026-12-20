// Finds out what the paths stand for that the user chose: folders expand, subtitles are put aside. The disk is read on
// worker threads, because a sleeping disk or a dead network place may take a minute to answer.
#pragma once
#include <windows.h>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "core/media_types.h"

namespace atom {

class PathOpener {
public:
    struct Found {
        ExpandedPaths files;
        bool play = false;                  // else the files only join the list
        uint32_t before = 0;                // id of the playlist item they go in front of, 0 = the end
    };
    explicit PathOpener(std::function<void(Found)> onFound) : onFound_(std::move(onFound)) {}
    ~PathOpener();                          // never waits for a disk

    void notify(HWND hwnd, UINT message) { hwnd_ = hwnd; message_ = message; }     // posted when pump() has work
    // Waits a moment, so that the files are usually there when this returns. Files to play never wait for an earlier
    // request; everything else keeps its order.
    void open(std::vector<std::wstring> paths, bool play, uint32_t before);
    void pump();

    bool playWaits() const;                 // the user chose something to play that is still being looked up
    void dropPlay();                        // the user decided otherwise: it only joins the list
private:
    struct Job;
    std::function<void(Found)> onFound_;
    HWND hwnd_ = nullptr;
    UINT message_ = 0;
    std::deque<std::shared_ptr<Job>> jobs_;
};

}  // namespace atom
