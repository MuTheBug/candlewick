#include "net/ws_client.hpp"

#include <curl/curl.h>
#include <poll.h>

#include <chrono>
#include <vector>

#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

namespace {

// Sends one complete text frame, retrying while the socket is busy.
bool wsSendText(CURL* curl, const std::string& text) {
    size_t offset = 0;
    double deadline = monoSeconds() + 5.0;
    while (offset < text.size()) {
        size_t sent = 0;
        CURLcode rc = curl_ws_send(curl, text.data() + offset, text.size() - offset, &sent, 0, CURLWS_TEXT);
        if (rc == CURLE_OK) {
            offset += sent;
            continue;
        }
        if (rc == CURLE_AGAIN) {
            offset += sent;
            if (monoSeconds() > deadline) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        return false;
    }
    return true;
}

std::string topicOp(const char* op, const std::vector<std::string>& topics) {
    std::string s = std::string("{\"op\":\"") + op + "\",\"args\":[";
    for (size_t i = 0; i < topics.size(); ++i) {
        if (i) s += ',';
        s += '"' + topics[i] + '"';
    }
    s += "]}";
    return s;
}

// Bybit accepts at most 10 topics per request on some streams.
bool sendOps(CURL* curl, const char* op, const std::vector<std::string>& topics) {
    for (size_t i = 0; i < topics.size(); i += 10) {
        std::vector<std::string> chunk(topics.begin() + i, topics.begin() + std::min(topics.size(), i + 10));
        if (!wsSendText(curl, topicOp(op, chunk))) return false;
    }
    return true;
}

}  // namespace

WsClient::~WsClient() { stop(); }

void WsClient::start(const std::string& url, MessageFn onMessage, StatusFn onStatus) {
    stop();
    stop_ = false;
    onMessage_ = std::move(onMessage);
    onStatus_ = std::move(onStatus);
    thread_ = std::thread([this, url] { run(url); });
}

void WsClient::stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    connected_ = false;
}

void WsClient::setTopics(const std::set<std::string>& topics) {
    std::lock_guard lock(topicsMu_);
    wanted_ = topics;
}

void WsClient::run(std::string url) {
    double backoff = 1.0;
    auto sleepInterruptible = [this](double seconds) {
        double until = monoSeconds() + seconds;
        while (!stop_ && monoSeconds() < until) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    };

    while (!stop_) {
        CURL* curl = curl_easy_init();
        if (!curl) {
            sleepInterruptible(backoff);
            continue;
        }
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 2L);  // 2 = WebSocket upgrade
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "candlewick/0.1");

        CURLcode rc = curl_easy_perform(curl);
        if (rc != CURLE_OK) {
            std::string err = curl_easy_strerror(rc);
            curl_easy_cleanup(curl);
            if (onStatus_) onStatus_(false, "connect failed: " + err);
            sleepInterruptible(backoff);
            backoff = std::min(backoff * 2, 30.0);
            continue;
        }

        connected_ = true;
        backoff = 1.0;
        if (onStatus_) onStatus_(true, "connected");

        curl_socket_t sock = CURL_SOCKET_BAD;
        curl_easy_getinfo(curl, CURLINFO_ACTIVESOCKET, &sock);

        std::set<std::string> active;
        std::string message;
        std::vector<char> buf(256 * 1024);
        double lastPing = monoSeconds();
        double lastRecv = monoSeconds();
        bool alive = true;

        while (alive && !stop_) {
            // Reconcile subscriptions with what the app wants.
            std::set<std::string> wanted;
            {
                std::lock_guard lock(topicsMu_);
                wanted = wanted_;
            }
            if (wanted != active) {
                std::vector<std::string> add, remove;
                for (const auto& t : wanted)
                    if (!active.count(t)) add.push_back(t);
                for (const auto& t : active)
                    if (!wanted.count(t)) remove.push_back(t);
                if (!remove.empty() && !sendOps(curl, "unsubscribe", remove)) alive = false;
                if (!add.empty() && !sendOps(curl, "subscribe", add)) alive = false;
                active = wanted;
            }

            if (monoSeconds() - lastPing > 20.0) {
                if (!wsSendText(curl, "{\"op\":\"ping\"}")) alive = false;
                lastPing = monoSeconds();
            }

            // Drain everything that is already readable.
            for (;;) {
                size_t rlen = 0;
                const curl_ws_frame* meta = nullptr;
                rc = curl_ws_recv(curl, buf.data(), buf.size(), &rlen, &meta);
                if (rc == CURLE_AGAIN) break;
                if (rc != CURLE_OK || !meta) {
                    alive = false;
                    break;
                }
                lastRecv = monoSeconds();
                if (meta->flags & CURLWS_CLOSE) {
                    alive = false;
                    break;
                }
                if (meta->flags & (CURLWS_PING | CURLWS_PONG)) continue;  // curl answers pings itself
                message.append(buf.data(), rlen);
                if (meta->bytesleft == 0 && !(meta->flags & CURLWS_CONT)) {
                    if (onMessage_) onMessage_(message);
                    message.clear();
                }
            }

            if (monoSeconds() - lastRecv > 60.0) {
                alive = false;  // nothing heard (not even pong) for a minute
                break;
            }
            if (alive && sock != CURL_SOCKET_BAD) {
                pollfd pfd{sock, POLLIN, 0};
                ::poll(&pfd, 1, 200);
            }
        }

        connected_ = false;
        curl_easy_cleanup(curl);
        if (!stop_) {
            if (onStatus_) onStatus_(false, "disconnected, reconnecting");
            sleepInterruptible(backoff);
            backoff = std::min(backoff * 2, 30.0);
        }
    }
}

}  // namespace cw
