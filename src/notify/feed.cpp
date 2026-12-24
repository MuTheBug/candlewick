#include "notify/feed.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>

#include "core/util.hpp"

namespace cw::feed {

namespace {

constexpr size_t kKeep = 200;  // in memory and in the file

struct State {
    std::mutex mu;
    std::condition_variable cv;
    std::deque<Item> items;
    int64_t seq = 0;
    std::string store;
    std::function<void()> listener;
};

State& st() {
    static State* s = new State();  // never destroyed: background threads may publish while the process ends
    return *s;
}

void saveLocked(State& s) {
    if (s.store.empty()) return;
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& it : s.items) arr.push_back({{"seq", it.seq}, {"time", it.time}, {"kind", it.kind}, {"text", it.text}, {"loud", it.loud}});
    writeFile(s.store, nlohmann::json{{"seq", s.seq}, {"items", arr}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

std::vector<Item> collect(State& s, int64_t after, size_t max) {
    std::vector<Item> out;
    for (const auto& it : s.items)
        if (it.seq > after) out.push_back(it);
    if (out.size() > max) out.erase(out.begin(), out.end() - static_cast<std::ptrdiff_t>(max));
    return out;
}

}  // namespace

void setStore(const std::string& path) {
    State& s = st();
    std::lock_guard lock(s.mu);
    s.store = path;
    auto text = readFile(path);
    if (!text) return;
    try {
        auto j = nlohmann::json::parse(*text);
        s.seq = std::max(s.seq, j.value("seq", static_cast<int64_t>(0)));
        s.items.clear();
        for (const auto& x : j.value("items", nlohmann::json::array())) {
            Item it;
            it.seq = x.value("seq", static_cast<int64_t>(0));
            it.time = x.value("time", 0.0);
            it.kind = x.value("kind", 1);
            it.text = x.value("text", std::string());
            it.loud = x.value("loud", false);
            if (it.seq > 0 && !it.text.empty()) s.items.push_back(std::move(it));
        }
        while (s.items.size() > kKeep) s.items.pop_front();
    } catch (...) {
        // A damaged file: start a fresh list, keep the numbering going forward.
    }
}

void publish(int kind, const std::string& text, bool loud) {
    State& s = st();
    std::function<void()> listener;
    {
        std::lock_guard lock(s.mu);
        Item it;
        it.seq = ++s.seq;
        it.time = nowSeconds();
        it.kind = kind;
        it.text = text;
        it.loud = loud;
        s.items.push_back(std::move(it));
        while (s.items.size() > kKeep) s.items.pop_front();
        saveLocked(s);
        listener = s.listener;
    }
    s.cv.notify_all();
    if (listener) listener();
}

std::vector<Item> since(int64_t seq, size_t max) {
    State& s = st();
    std::lock_guard lock(s.mu);
    return collect(s, seq, max);
}

std::vector<Item> waitAfter(int64_t seq, int timeoutMs, size_t max) {
    State& s = st();
    std::unique_lock lock(s.mu);
    s.cv.wait_for(lock, std::chrono::milliseconds(std::max(0, timeoutMs)), [&] { return s.seq > seq; });
    return collect(s, seq, max);
}

int64_t lastSeq() {
    State& s = st();
    std::lock_guard lock(s.mu);
    return s.seq;
}

void setListener(std::function<void()> fn) {
    State& s = st();
    std::lock_guard lock(s.mu);
    s.listener = std::move(fn);
}

}  // namespace cw::feed
