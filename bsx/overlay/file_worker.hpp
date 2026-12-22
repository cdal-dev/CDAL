// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace bsx::overlay {
// Settings, HUD and skin files are read and written here, so a slow disk or a virus scanner
// can't hold up FRAME. One thread, started by the first job, runs them in order.
class FileWorker {
public:
    using Job = std::function<bool()>;
    using Done = std::function<void(bool ok)>;

    FileWorker() = default;
    FileWorker(const FileWorker&) = delete;
    FileWorker& operator=(const FileWorker&) = delete;
    ~FileWorker() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        wake_.notify_all();
        if (thread_.joinable()) thread_.join(); // queued saves still run
    }
    // A waiting job with the same key is replaced: only the newest state of a file matters.
    // done, if given, runs on FRAME (deliver()).
    void post(std::string key, Job job, Done done = {}) {
        std::unique_lock<std::mutex> lock(mutex_);
        for (auto& item : queue_) {
            if (item.key != key) continue;
            item.job = std::move(job);
            item.done = std::move(done);
            return;
        }
        queue_.push_back({std::move(key), std::move(job), std::move(done)});
        if (!thread_.joinable()) {
            try {
                thread_ = std::thread([this] { run(); });
            } catch (...) { // no thread to be had: do it here rather than lose the save
                Item item = std::move(queue_.back());
                queue_.pop_back();
                lock.unlock();
                finish(item);
                return;
            }
        }
        lock.unlock();
        wake_.notify_one();
    }
    // FRAME: runs the done callbacks of finished jobs.
    void deliver() {
        std::vector<std::pair<Done, bool>> ready;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (finished_.empty()) return;
            ready.swap(finished_);
        }
        for (auto& [done, ok] : ready) done(ok);
    }
    // Tests: waits until nothing is queued or running.
    void wait_idle() {
        std::unique_lock<std::mutex> lock(mutex_);
        idle_.wait(lock, [&] { return queue_.empty() && !running_; });
    }

private:
    struct Item {
        std::string key;
        Job job;
        Done done;
    };
    void finish(Item& item) {
        bool ok = false;
        try { ok = item.job(); } catch (...) {}
        if (!item.done) return;
        std::lock_guard<std::mutex> lock(mutex_);
        finished_.emplace_back(std::move(item.done), ok);
    }
    void run() {
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            wake_.wait(lock, [&] { return stop_ || !queue_.empty(); });
            if (queue_.empty()) return;
            Item item = std::move(queue_.front());
            queue_.pop_front();
            running_ = true;
            lock.unlock();
            finish(item);
            lock.lock();
            running_ = false;
            if (queue_.empty()) idle_.notify_all();
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_, idle_;
    std::deque<Item> queue_;
    std::vector<std::pair<Done, bool>> finished_;
    std::thread thread_;
    bool stop_ = false, running_ = false;
};
} // namespace bsx::overlay
