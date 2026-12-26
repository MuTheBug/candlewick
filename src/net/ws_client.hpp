// WebSocket client tailored to Bybit's public streams: it keeps a set of
// subscribed topics, sends the {"op":"ping"} heartbeat Bybit requires every
// 20 seconds, and reconnects with backoff when the connection drops.
//
// It uses libcurl's WebSocket API when the system's libcurl has it. Many
// distributions (Ubuntu 24.04, Debian 12) build libcurl without WebSockets,
// so the client then speaks the protocol itself over OpenSSL. Setting
// CANDLEWICK_WS=native or CANDLEWICK_WS=curl picks one explicitly.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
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

// The protocol pieces of the built-in client (RFC 6455), exposed for tests.
namespace ws {

struct Url {
    bool tls = false;
    std::string host;        // without brackets for IPv6
    int port = 0;
    std::string hostHeader;  // the Host header: brackets and a non-default port included
    std::string target;      // path and query, at least "/"
};
bool parseUrl(const std::string& url, Url& out);

std::string base64(const unsigned char* data, size_t n);
// The Sec-WebSocket-Accept value a server must answer for `key`.
std::string acceptKey(const std::string& key);
// One frame as a client sends it (always masked).
std::string encodeFrame(int opcode, std::string_view payload, uint32_t maskKey, bool fin = true);

struct Frame {
    bool fin = true;
    int opcode = 0;  // 0 continuation, 1 text, 2 binary, 8 close, 9 ping, 10 pong
    std::string payload;
};

// Cuts a byte stream into frames (masked or not).
class FrameReader {
public:
    void feed(const char* data, size_t n);
    // 1: `f` holds the next frame; 0: more bytes are needed; -1: the stream is broken.
    int next(Frame& f);

private:
    std::string buf_;
    size_t pos_ = 0;
};

}  // namespace ws

}  // namespace cw
