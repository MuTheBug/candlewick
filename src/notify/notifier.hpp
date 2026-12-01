// Optional alerts to Telegram: trades, pauses, halts, errors and a daily
// summary. Nothing is sent unless a bot token and chat id are configured
// (token: Settings > Alerts, keys.json, or CANDLEWICK_TELEGRAM_TOKEN).
// Messages go out from a background thread so trading never waits on them.
#pragma once

#include <memory>
#include <string>

#include "core/task_queue.hpp"

namespace cw {

class Notifier {
public:
    Notifier(std::string botToken, std::string chatId);
    ~Notifier();  // waits up to 5 s for queued messages (e.g. "stopped") to go out
    Notifier(const Notifier&) = delete;
    Notifier& operator=(const Notifier&) = delete;
    bool enabled() const { return !token_.empty() && !chat_.empty(); }
    void send(const std::string& text);  // asynchronous, best effort
    // Blocking send for the "Test" button; returns an error text or "".
    std::string sendNow(const std::string& text);

private:
    std::string token_, chat_;
    std::unique_ptr<Worker> worker_;
};

}  // namespace cw
