// Runs one AI request (Claude CLI or API provider) at a time on a background
// thread; the UI polls take() each frame for the result.
#pragma once

#include <atomic>
#include <mutex>
#include <optional>
#include <thread>

#include "ai/claude_cli.hpp"
#include "core/util.hpp"

namespace cw {

class AsyncClaude {
public:
    AsyncClaude() = default;
    ~AsyncClaude() {
        cancel_ = true;
        if (th_.joinable()) th_.join();
    }
    AsyncClaude(const AsyncClaude&) = delete;
    AsyncClaude& operator=(const AsyncClaude&) = delete;

    bool busy() const { return busy_.load(); }
    double elapsed() const { return busy_ ? monoSeconds() - startedAt_ : 0.0; }

    bool start(ClaudeRequest req) {
        if (busy_) return false;
        if (th_.joinable()) th_.join();
        busy_ = true;
        cancel_ = false;
        startedAt_ = monoSeconds();
        th_ = std::thread([this, req = std::move(req)] {
            ClaudeResult r = runAi(req, &cancel_);
            {
                std::lock_guard lock(mu_);
                result_ = std::move(r);
            }
            busy_ = false;
        });
        return true;
    }

    void cancel() { cancel_ = true; }

    std::optional<ClaudeResult> take() {
        std::lock_guard lock(mu_);
        auto r = std::move(result_);
        result_.reset();
        return r;
    }

private:
    std::thread th_;
    std::atomic<bool> busy_{false};
    std::atomic<bool> cancel_{false};
    double startedAt_ = 0;
    std::mutex mu_;
    std::optional<ClaudeResult> result_;
};

}  // namespace cw
