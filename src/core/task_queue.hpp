// Two small concurrency helpers.
//
// Worker:          runs jobs one at a time on a background thread, so slow
//                  network calls never freeze the UI.
// MainThreadQueue: collects callbacks from background threads; the UI thread
//                  drains it once per frame. All UI-owned state is therefore
//                  only ever modified on the UI thread.
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace cw {

class Worker {
public:
    explicit Worker(std::string name) : name_(std::move(name)) {
        thread_ = std::thread([this] { run(); });
    }
    ~Worker() { stop(); }

    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    void post(std::function<void()> job) {
        {
            std::lock_guard lock(mu_);
            if (stopping_) return;
            jobs_.push_back(std::move(job));
        }
        cv_.notify_one();
    }

    size_t pending() const {
        std::lock_guard lock(mu_);
        return jobs_.size() + (busy_ ? 1 : 0);
    }

    void stop() {
        {
            std::lock_guard lock(mu_);
            if (stopping_) return;
            stopping_ = true;
            jobs_.clear();
        }
        cv_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

private:
    void run() {
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock lock(mu_);
                cv_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
                if (stopping_) return;
                job = std::move(jobs_.front());
                jobs_.pop_front();
                busy_ = true;
            }
            try {
                job();
            } catch (...) {
                // A failing job must never take the worker down.
            }
            std::lock_guard lock(mu_);
            busy_ = false;
        }
    }

    std::string name_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> jobs_;
    bool stopping_ = false;
    bool busy_ = false;
    std::thread thread_;
};

class MainThreadQueue {
public:
    static MainThreadQueue& get() {
        static MainThreadQueue q;
        return q;
    }

    void post(std::function<void()> fn) {
        std::lock_guard lock(mu_);
        pending_.push_back(std::move(fn));
    }

    // Called by the UI thread once per frame.
    void drain() {
        std::vector<std::function<void()>> batch;
        {
            std::lock_guard lock(mu_);
            batch.swap(pending_);
        }
        for (auto& fn : batch) fn();
    }

private:
    std::mutex mu_;
    std::vector<std::function<void()>> pending_;
};

inline void postToMain(std::function<void()> fn) { MainThreadQueue::get().post(std::move(fn)); }

}  // namespace cw
