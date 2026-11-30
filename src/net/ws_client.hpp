// WebSocket client built on libcurl's WebSocket API, tailored to Bybit's
// public streams: it keeps a set of subscribed topics, sends the
// {"op":"ping"} heartbeat Bybit requires every 20 seconds, and reconnects
// with backoff when the connection drops.
#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace cw {

class WsClient {
public:
    using MessageFn = std::function<void(const std::string&)>;
    using StatusFn = std::function<void(bool connected, const std::string& info)>;

    WsClient() = default;
    ~WsClient();

    WsClient(const WsClient&) = delete;
    WsClient& operator=(const WsClient&) = delete;

    // Starts (or restarts) the connection to `url`. Messages are delivered on
    // the client's own thread.
    void start(const std::string& url, MessageFn onMessage, StatusFn onStatus = {});
    void stop();

    // Replaces the subscription set; the client sends subscribe/unsubscribe
    // ops for the difference.
    void setTopics(const std::set<std::string>& topics);

    bool connected() const { return connected_.load(); }

private:
    void run(std::string url);

    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> connected_{false};
    MessageFn onMessage_;
    StatusFn onStatus_;

    std::mutex topicsMu_;
    std::set<std::string> wanted_;
};

}  // namespace cw
