// net/ws_client.hpp for Android, on top of OkHttp's WebSocket (NativeWs.kt).
// The connection thread behaves like the desktop client: it keeps the wanted
// topic set subscribed, sends Bybit's {"op":"ping"} every 20 seconds, drops a
// silent connection after a minute and reconnects with backoff. OkHttp calls
// back on its own thread through androidWsEvent().
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include "core/util.hpp"
#include "jni_env.hpp"
#include "net/ws_client.hpp"

namespace cw {

namespace {

// One live connection attempt: the state shared with OkHttp's callbacks.
struct Channel {
    std::mutex mu;
    std::condition_variable cv;
    bool open = false, closed = false;
    std::string closeReason;
    std::function<void(const std::string&)> onMessage;
    double lastRecv = 0;
};

std::mutex g_regMu;
std::map<int64_t, Channel*> g_channels;
std::atomic<int64_t> g_nextId{1};

bool javaSend(int64_t id, const std::string& text) {
    JNIEnv* e = jni::env();
    const auto& r = jni::refs();
    if (!e || !r.ws) return false;
    jstring t = jni::jstr(e, text);
    jboolean ok = e->CallStaticBooleanMethod(r.ws, r.wsSend, static_cast<jlong>(id), t);
    e->DeleteLocalRef(t);
    return !jni::clearException(e, "ws send") && ok;
}

void javaClose(int64_t id) {
    JNIEnv* e = jni::env();
    const auto& r = jni::refs();
    if (!e || !r.ws) return;
    e->CallStaticVoidMethod(r.ws, r.wsClose, static_cast<jlong>(id));
    jni::clearException(e, "ws close");
}

bool javaOpen(int64_t id, const std::string& url) {
    JNIEnv* e = jni::env();
    const auto& r = jni::refs();
    if (!e || !r.ws) return false;
    jstring u = jni::jstr(e, url);
    e->CallStaticVoidMethod(r.ws, r.wsOpen, static_cast<jlong>(id), u);
    e->DeleteLocalRef(u);
    return !jni::clearException(e, "ws open");
}

std::string topicOp(const char* op, const std::vector<std::string>& topics) {
    std::string s = std::string("{\"op\":\"") + op + "\",\"args\":[";
    for (size_t i = 0; i < topics.size(); ++i) {
        if (i) s += ',';
        s += '"' + topics[i] + '"';
    }
    return s + "]}";
}

// Bybit accepts at most 10 topics per request on some streams.
bool sendOps(int64_t id, const char* op, const std::vector<std::string>& topics) {
    for (size_t i = 0; i < topics.size(); i += 10) {
        std::vector<std::string> chunk(topics.begin() + static_cast<long>(i),
                                       topics.begin() + static_cast<long>(std::min(topics.size(), i + 10)));
        if (!javaSend(id, topicOp(op, chunk))) return false;
    }
    return true;
}

}  // namespace

// Called from Kotlin (OkHttp's thread). kind: 0 open, 1 text message, 2 closed/failed.
void androidWsEvent(int64_t id, int kind, const std::string& text) {
    std::lock_guard reg(g_regMu);  // held so the channel cannot go away meanwhile
    auto it = g_channels.find(id);
    if (it == g_channels.end()) return;
    Channel& ch = *it->second;
    if (kind == 1) {
        {
            std::lock_guard lock(ch.mu);
            ch.lastRecv = monoSeconds();
        }
        if (ch.onMessage) ch.onMessage(text);
        return;
    }
    std::lock_guard lock(ch.mu);
    if (kind == 0) {
        ch.open = true;
        ch.lastRecv = monoSeconds();
    } else {
        ch.closed = true;
        ch.closeReason = text;
    }
    ch.cv.notify_all();
}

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
        Channel ch;
        ch.onMessage = onMessage_;
        const int64_t id = g_nextId++;
        {
            std::lock_guard reg(g_regMu);
            g_channels[id] = &ch;
        }
        auto unregister = [&] {
            std::lock_guard reg(g_regMu);
            g_channels.erase(id);
        };
        bool opened = false;
        if (javaOpen(id, url)) {
            std::unique_lock lock(ch.mu);
            ch.cv.wait_for(lock, std::chrono::seconds(12), [&] { return ch.open || ch.closed || stop_.load(); });
            opened = ch.open && !ch.closed;
        }
        if (!opened) {
            std::string why;
            {
                std::lock_guard lock(ch.mu);
                why = ch.closeReason.empty() ? "timed out" : ch.closeReason;
            }
            javaClose(id);
            unregister();
            if (stop_) break;
            if (onStatus_) onStatus_(false, "connect failed: " + why);
            sleepInterruptible(backoff);
            backoff = std::min(backoff * 2, 30.0);
            continue;
        }
        connected_ = true;
        backoff = 1.0;
        if (onStatus_) onStatus_(true, "connected");

        std::set<std::string> active;
        double lastPing = monoSeconds();
        bool alive = true;
        while (alive && !stop_) {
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
                if (!remove.empty() && !sendOps(id, "unsubscribe", remove)) alive = false;
                if (!add.empty() && !sendOps(id, "subscribe", add)) alive = false;
                active = wanted;
            }
            if (monoSeconds() - lastPing > 20.0) {
                if (!javaSend(id, "{\"op\":\"ping\"}")) alive = false;
                lastPing = monoSeconds();
            }
            std::unique_lock lock(ch.mu);
            ch.cv.wait_for(lock, std::chrono::milliseconds(200), [&] { return ch.closed; });
            if (ch.closed) alive = false;
            if (monoSeconds() - ch.lastRecv > 60.0) alive = false;  // nothing heard (not even pong) for a minute
        }
        connected_ = false;
        javaClose(id);
        unregister();
        if (!stop_) {
            if (onStatus_) onStatus_(false, "disconnected, reconnecting");
            sleepInterruptible(backoff);
            backoff = std::min(backoff * 2, 30.0);
        }
    }
}

}  // namespace cw
