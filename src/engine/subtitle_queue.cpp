#include "engine/subtitle_queue.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "engine/subtitle_finder.h"

namespace atom {

struct SubtitleQueue::Shared {
    struct Result { uint64_t round; bool found; std::vector<File> files; };     // not found: one that the user chose

    std::function<void()> ready;
    std::atomic<uint64_t> round{0};
    std::mutex lock;
    std::vector<Result> results;

    void hand(Result result) {
        {
            const std::lock_guard guard(lock);
            results.push_back(std::move(result));
        }
        ready();
    }
};

// The engine keeps every subtitle file of a film in memory, so together they get the limits of a single one.
class SubtitleQueue::Budget {
public:
    SubtitleCheck check(const std::wstring& path) {
        const std::lock_guard guard(lock_);                 // one at a time
        if (std::ranges::find(counted_, path) != counted_.end()) return checkSubtitle(path);       // chosen once more: the engine keeps one copy
        const SubtitleCheck result = checkSubtitle(path, used_);
        if (result == SubtitleCheck::Fine) counted_.push_back(path);
        return result;
    }

private:
    std::mutex lock_;
    SubtitleText used_;
    std::vector<std::wstring> counted_;
};

namespace {

std::wstring displayLanguage() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    return LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0) ? name : L"en";
}

}  // namespace

SubtitleQueue::SubtitleQueue(std::function<void()> ready) : shared_(std::make_shared<Shared>()), budget_(std::make_shared<Budget>()) {
    shared_->ready = std::move(ready);
}

void SubtitleQueue::reset() {
    shared_->round = ++round_;
    budget_ = std::make_shared<Budget>();
    entries_.clear();
    finding_ = false;
}

void SubtitleQueue::find(const std::wstring& film) {
    finding_ = true;
    std::thread([shared = shared_, budget = budget_, round = round_, film] {
        const std::vector<FoundSubtitle> found = findSubtitles(film, displayLanguage());
        std::vector<const FoundSubtitle*> byRank;
        for (const FoundSubtitle& file : found) byRank.push_back(&file);
        std::ranges::stable_sort(byRank, {}, &FoundSubtitle::rank);
        // The best ones come first.
        std::erase_if(byRank, [&](const FoundSubtitle* file) { return shared->round != round || budget->check(file->path) != SubtitleCheck::Fine; });
        std::vector<File> files;                // in the order they were found
        for (const FoundSubtitle& file : found)
            if (std::ranges::find(byRank, &file) != byRank.end()) files.push_back({file.path, false, &file == byRank.front()});
        shared->hand({round, true, std::move(files)});
    }).detach();
}

void SubtitleQueue::choose(const std::wstring& path) {
    entries_.push_back({File{path, true}});
    std::thread([shared = shared_, budget = budget_, round = round_, path] {
        shared->hand({round, false, {File{path, true, false, budget->check(path)}}});
    }).detach();
}

std::optional<SubtitleQueue::File> SubtitleQueue::next() {
    collect();
    if (finding_ || entries_.empty() || !entries_.front().checked) return std::nullopt;
    File file = std::move(entries_.front().file);
    entries_.pop_front();
    return file;
}

void SubtitleQueue::collect() {
    std::vector<Shared::Result> results;
    {
        const std::lock_guard guard(shared_->lock);
        results.swap(shared_->results);
    }
    for (Shared::Result& result : results) {
        if (result.round != round_) continue;
        if (result.found) {
            finding_ = false;
            for (auto file = result.files.rbegin(); file != result.files.rend(); ++file) entries_.push_front({std::move(*file), true});
        } else {
            const File& chosen = result.files.front();
            const auto entry = std::ranges::find_if(entries_, [&](const Entry& waiting) { return !waiting.checked && waiting.file.path == chosen.path; });
            *entry = {chosen, true};
        }
    }
}

}  // namespace atom
