#include "app/path_opener.h"

#include <algorithm>
#include <atomic>
#include <thread>

namespace atom {
namespace {

constexpr DWORD kPatienceMs = 50;
constexpr size_t kMaxFiles = 100'000;       // of one request

}  // namespace

struct PathOpener::Job {
    std::vector<std::wstring> paths;
    Found found;                            // the worker writes found.files, and only before `done`
    HWND hwnd = nullptr;
    UINT message = 0;
    std::atomic<bool> done = false;
    std::thread worker;

    void run() {
        ExpandedPaths files = expandPaths(paths);
        if (files.media.size() > kMaxFiles) files.media.resize(kMaxFiles);
        found.files = std::move(files);
        done = true;
        PostMessageW(hwnd, message, 0, 0);
    }
};

PathOpener::~PathOpener() {
    for (const std::shared_ptr<Job>& job : jobs_) {
        CancelSynchronousIo(job->worker.native_handle());
        job->worker.detach();               // it only touches its own job
    }
}

void PathOpener::open(std::vector<std::wstring> paths, bool play, uint32_t before) {
    const auto job = std::make_shared<Job>();
    job->paths = std::move(paths);
    job->found.play = play;
    job->found.before = before;
    job->hwnd = hwnd_;
    job->message = message_;
    job->worker = std::thread([job] { job->run(); });
    jobs_.push_back(job);
    WaitForSingleObject(job->worker.native_handle(), kPatienceMs);
    pump();
}

void PathOpener::pump() {
    const auto ready = [this] {
        return std::ranges::find_if(jobs_, [this](const auto& job) { return job->done && (job == jobs_.front() || job->found.play); });
    };
    for (auto next = ready(); next != jobs_.end(); next = ready()) {
        const std::shared_ptr<Job> job = *next;
        if (job->found.play)                // the last choice counts, whatever comes out of the earlier ones
            for (auto earlier = jobs_.begin(); earlier != next; ++earlier) (*earlier)->found.play = false;
        jobs_.erase(next);
        job->worker.join();
        onFound_(std::move(job->found));
    }
}

bool PathOpener::playWaits() const {
    return std::ranges::any_of(jobs_, [](const auto& job) { return job->found.play; });
}

void PathOpener::dropPlay() {
    for (const std::shared_ptr<Job>& job : jobs_) job->found.play = false;
}

}  // namespace atom
