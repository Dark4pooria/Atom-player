// The subtitle files on their way into the engine: first the ones that belong to the film, then the ones the user chose.
// The disk is read on worker threads; every method is called on the window's thread and returns at once.
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include "engine/subtitle_gate.h"

namespace atom {

class SubtitleQueue {
public:
    struct File {
        std::wstring path;
        bool chosen = false;        // by the user, who wants to hear why it does not work
        bool preferred = false;     // the one to show of those found by themselves
        SubtitleCheck check = SubtitleCheck::Fine;
    };

    explicit SubtitleQueue(std::function<void()> ready);    // called on a worker thread when next() may have something

    void reset();                                           // forgets everything; what is still being read is ignored
    void find(const std::wstring& film);
    void choose(const std::wstring& path);
    std::optional<File> next();                             // in order, so nothing while an earlier one is still being read

private:
    struct Shared;
    class Budget;
    std::shared_ptr<Shared> shared_;                        // with the worker threads
    std::shared_ptr<Budget> budget_;                        // of this film: what was found and what was chosen together
    struct Entry { File file; bool checked = false; };
    std::deque<Entry> entries_;
    uint64_t round_ = 0;
    bool finding_ = false;

    void collect();
};

}  // namespace atom
