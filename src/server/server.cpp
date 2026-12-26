#include "server/server.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <openssl/crypto.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <nlohmann/json.hpp>

#include "core/log.hpp"
#include "core/util.hpp"
#include "engine/engine.hpp"
#include "notify/feed.hpp"
#include "server/frame_delta.hpp"

namespace cw::server {

using json = nlohmann::json;

namespace {

constexpr size_t kKeepFrames = 8;       // chart frames phones may still have
constexpr double kStateEvery = 0.5;     // seconds between state checks while a phone is watching
constexpr double kActiveFor = 120;      // a phone counts as watching this long after its last request

std::string hashHex(const std::string& s) {
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

Response jsonResponse(int status, const json& j) {
    Response r;
    r.status = status;
    r.body = j.dump(-1, ' ', false, json::error_handler_t::replace);
    return r;
}

Response error(int status, const std::string& text) { return jsonResponse(status, {{"error", text}}); }

double num(const std::string& s, double fallback) {
    try {
        return s.empty() ? fallback : std::stod(s);
    } catch (...) {
        return fallback;
    }
}

void mkdirs(const std::string& dir) {
    for (size_t i = 1; i <= dir.size(); ++i)
        if (i == dir.size() || dir[i] == '/') ::mkdir(dir.substr(0, i).c_str(), 0700);
}

}  // namespace

std::string guessAddress(bool* isPublic) {
    if (isPublic) *isPublic = false;
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return "";
    std::string pub, priv;
    for (ifaddrs* a = list; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
        uint32_t ip = ntohl(reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr.s_addr);
        uint8_t b0 = ip >> 24, b1 = (ip >> 16) & 0xFF;
        if (b0 == 127 || (b0 == 169 && b1 == 254)) continue;
        char host[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr, host, sizeof host);
        const bool privateNet = b0 == 10 || (b0 == 172 && b1 >= 16 && b1 < 32) || (b0 == 192 && b1 == 168) ||
                                (b0 == 100 && b1 >= 64 && b1 < 128);
        if (!privateNet && pub.empty()) pub = host;
        if (privateNet && priv.empty()) priv = host;
    }
    freeifaddrs(list);
    if (!pub.empty()) {
        if (isPublic) *isPublic = true;
        return pub;
    }
    return priv;
}

Server::Server(Identity id, std::string dataRoot, std::vector<std::string> argv)
    : id_(std::move(id)), root_(std::move(dataRoot)), argv_(std::move(argv)), started_(nowSeconds()) {}

Server::~Server() { stop(); }

void Server::start() {
    feed::setListener([this] { cv_.notify_all(); });
    pub_ = std::thread([this] { publisher(); });
}

void Server::stop() {
    quit_ = true;
    cv_.notify_all();
    if (pub_.joinable()) pub_.join();
}

void Server::setExchangeStatus(const std::string& s) {
    std::lock_guard lock(mu_);
    exchange_ = s;
}

bool Server::authorized(const Request& r, Response& deny) {
    std::string h = r.header("authorization");
    std::string token = h.rfind("Bearer ", 0) == 0 ? h.substr(7) : std::string();
    const bool ok = token.size() == id_.token.size() && CRYPTO_memcmp(token.data(), id_.token.data(), token.size()) == 0;
    {
        std::lock_guard lock(authMu_);
        double now = monoSeconds();
        if (failures_.size() > 10000) failures_.clear();
        Failures& f = failures_[r.peer];
        if (now - f.since > 900) f = Failures{0, now};
        if (f.count >= 30) {
            deny = error(429, "too many wrong tokens from this address; try again in 15 minutes");
            deny.close = true;
            return false;
        }
        if (ok) return true;
        ++f.count;
    }
    logWarn("server: wrong or missing token from " + r.peer);
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    deny = error(401, "wrong access token: pair the app with this server again");
    return false;
}

Response Server::handle(const Request& r) {
    if (r.path.rfind("/v1/", 0) != 0) return error(404, "not found");
    Response deny;
    if (!authorized(r, deny)) return deny;
    {
        std::lock_guard lock(mu_);
        lastActivity_ = monoSeconds();
    }
    if (restarting_) return error(503, "the server is restarting");
    if (r.path == "/v1/hello" && r.method == "GET") return hello();
    if (r.path == "/v1/call" && r.method == "POST") return call(r);
    if (r.path == "/v1/sync" && r.method == "GET") return sync(r);
    if (r.path == "/v1/events" && r.method == "GET") return events(r);
    if (r.path == "/v1/import" && r.method == "POST") return importSetup(r);
    return error(404, "not found");
}

Response Server::hello() {
    std::string exchange;
    {
        std::lock_guard lock(mu_);
        exchange = exchange_;
    }
    return jsonResponse(200, {{"app", "candlewick-server"},
                              {"version", kServerVersion},
                              {"time", nowSeconds()},
                              {"uptime", nowSeconds() - started_},
                              {"exchange", exchange},
                              {"eventSeq", feed::lastSeq()}});
}

Response Server::call(const Request& r) {
    // The same rid twice (the phone retried after a dropped connection) runs the command once.
    const std::string rid = r.header("x-request-id");
    std::shared_future<std::string> answer;
    std::shared_ptr<std::promise<std::string>> mine;
    if (!rid.empty() && rid.size() <= 100) {
        std::lock_guard lock(callsMu_);
        double now = monoSeconds();
        for (auto it = calls_.begin(); it != calls_.end();)
            it = now - it->second.at > 1800 ? calls_.erase(it) : std::next(it);
        auto it = calls_.find(rid);
        if (it != calls_.end()) {
            answer = it->second.answer;
        } else if (calls_.size() < 2000) {
            mine = std::make_shared<std::promise<std::string>>();
            answer = mine->get_future().share();
            calls_[rid] = Call{answer, now};
        }
    }
    Response res;
    if (!answer.valid()) {
        res.body = Engine::get().call(r.body);
    } else {
        if (mine) mine->set_value(Engine::get().call(r.body));
        if (answer.wait_for(std::chrono::seconds(60)) != std::future_status::ready) return error(503, "the engine is busy");
        res.body = answer.get();
    }
    refreshState();  // the phone sees the effect of its command in its next sync
    return res;
}

void Server::refreshState() {
    std::string s = Engine::get().call(R"({"op":"state"})");
    if (s.find("\"error\"") != std::string::npos && s.size() < 200) return;  // not running (restarting)
    std::string h = hashHex(s);
    {
        std::lock_guard lock(mu_);
        stateAt_ = monoSeconds();
        if (h == stateHash_) return;
        state_ = std::move(s);
        stateHash_ = h;
    }
    cv_.notify_all();
}

void Server::refreshChart() {
    int64_t v = Engine::get().chartVersion();
    {
        std::lock_guard lock(mu_);
        if (v == chartVersion_) return;
    }
    ChartFrame f = Engine::get().chartFrame();
    auto data = std::make_shared<const std::vector<double>>(std::move(f.data));
    {
        std::lock_guard lock(mu_);
        chartVersion_ = v;
        chartHeader_ = std::move(f.header);
        chartData_ = std::move(data);
    }
    cv_.notify_all();
}

void Server::publisher() {
    while (!quit_) {
        double now = monoSeconds();
        double active, chartWanted, stateAt;
        {
            std::lock_guard lock(mu_);
            active = lastActivity_;
            chartWanted = lastChartWanted_;
            stateAt = stateAt_;
        }
        if (!restarting_ && now - active < kActiveFor) {
            if (now - stateAt >= kStateEvery) refreshState();
            if (now - chartWanted < kActiveFor) refreshChart();
        }
        std::unique_lock lock(mu_);
        cv_.wait_for(lock, std::chrono::milliseconds(150), [this] { return quit_.load(); });
    }
}

Response Server::sync(const Request& r) {
    const std::string haveState = r.param("s");
    const int64_t haveChart = static_cast<int64_t>(num(r.param("c"), 0));
    const bool wantChart = r.param("chart") == "1";
    const int64_t haveEvents = static_cast<int64_t>(num(r.param("e"), -1));
    const double wait = std::clamp(num(r.param("wait"), 20), 0.0, 40.0);
    {
        std::lock_guard lock(mu_);
        if (wantChart) lastChartWanted_ = monoSeconds();
    }
    // Fresh answers for a phone that just came back.
    double stateAt;
    {
        std::lock_guard lock(mu_);
        stateAt = stateAt_;
    }
    if (monoSeconds() - stateAt > 1.0) refreshState();
    if (wantChart) refreshChart();

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>(wait * 1000));
    std::unique_lock lock(mu_);
    for (;;) {
        const int64_t seq = feed::lastSeq();
        const bool stateNew = !stateHash_.empty() && stateHash_ != haveState;
        const bool chartNew = wantChart && chartVersion_ > 0 && chartVersion_ != haveChart && chartData_;
        const bool eventsNew = haveEvents >= 0 && seq != haveEvents;
        if (stateNew || chartNew || eventsNew || quit_ || restarting_ || std::chrono::steady_clock::now() >= deadline) break;
        cv_.wait_until(lock, std::min(deadline, std::chrono::steady_clock::now() + std::chrono::milliseconds(250)));
    }

    json meta = {{"stateHash", stateHash_}, {"time", nowSeconds()}, {"eventSeq", feed::lastSeq()}};
    std::string statePart = stateHash_ != haveState ? state_ : std::string();
    std::string headerPart, payload;
    uint8_t kind = 0;
    int64_t base = 0;
    uint32_t count = 0;
    if (wantChart && chartData_ && chartVersion_ != haveChart) {
        auto data = chartData_;
        headerPart = chartHeader_;
        meta["chartVersion"] = chartVersion_;
        count = static_cast<uint32_t>(data->size());
        std::shared_ptr<const std::vector<double>> old;
        for (const auto& [v, d] : sent_)
            if (v == haveChart) old = d;
        const int64_t version = chartVersion_;
        if (std::none_of(sent_.begin(), sent_.end(), [&](const auto& p) { return p.first == version; })) {
            sent_.emplace_back(version, data);
            while (sent_.size() > kKeepFrames) sent_.pop_front();
        }
        lock.unlock();  // the diff can take a few milliseconds: do not hold up other phones
        if (old) {
            Delta d = diff(*old, *data);
            std::string enc;
            encode(d, enc);
            if (enc.size() < data->size() * 8) {
                kind = 2;
                base = haveChart;
                payload = std::move(enc);
            }
        }
        if (kind == 0) {
            kind = 1;
            encodeFull(*data, payload);
        }
    } else {
        meta["chartVersion"] = haveChart;
        lock.unlock();
    }
    if (haveEvents >= 0) {
        json items = json::array();
        for (const auto& it : feed::since(haveEvents, 50))
            items.push_back({{"seq", it.seq}, {"time", it.time}, {"kind", it.kind}, {"text", it.text}});
        meta["events"] = items;
    }
    std::string metaText = meta.dump(-1, ' ', false, json::error_handler_t::replace);
    Response res;
    res.type = "application/x-candlewick-sync";
    std::string& out = res.body;
    out.reserve(32 + metaText.size() + statePart.size() + headerPart.size() + payload.size());
    out += "CWS2";
    putU32(out, static_cast<uint32_t>(metaText.size()));
    out += metaText;
    putU32(out, static_cast<uint32_t>(statePart.size()));
    out += statePart;
    putU32(out, static_cast<uint32_t>(headerPart.size()));
    out += headerPart;
    out += static_cast<char>(kind);
    putU64(out, static_cast<uint64_t>(base));
    putU32(out, count);
    out += payload;
    return res;
}

std::string Server::summaryJson() {
    std::string s;
    {
        std::lock_guard lock(mu_);
        s = state_;
    }
    json o = json::object();
    try {
        json st = json::parse(s);
        o["env"] = st.value("env", 0);
        o["auto"] = st.value("auto", json::object());
        o["runner"] = st.value("runner", json::object());
        o["keepRunning"] = st.value("keepRunning", false);
        o["odds"] = st.value("odds", json::object());
        o["gainers"] = st.value("gainers", json::object());
        o["echo"] = st.value("echo", json::object());
        o["aiEnabled"] = st.value("aiEnabled", true);
        o["riskSetup"] = st.value("riskSetup", json::object());
        o["equity"] = st.value("account", json::object()).value("equity", 0.0);
        o["positions"] = st.value("positions", json::array()).size();
        o["marketError"] = st.value("marketError", std::string());
    } catch (...) {
    }
    return o.dump();
}

Response Server::events(const Request& r) {
    const int64_t since = static_cast<int64_t>(num(r.param("since"), -1));
    const double wait = std::clamp(num(r.param("wait"), 30), 0.0, 60.0);
    double stateAt;
    {
        std::lock_guard lock(mu_);
        stateAt = stateAt_;
    }
    if (monoSeconds() - stateAt > 5.0) refreshState();
    json items = json::array();
    // since < 0: a phone starting to listen learns where the list is; since past the end: the
    // server's list was reset, so the phone starts again from here.
    if (since >= 0 && since <= feed::lastSeq())
        for (const auto& it : feed::waitAfter(since, static_cast<int>(wait * 1000), 50))
            items.push_back({{"seq", it.seq}, {"time", it.time}, {"kind", it.kind}, {"text", it.text}});
    json out = {{"seq", feed::lastSeq()}, {"items", items}, {"time", nowSeconds()}};
    out["summary"] = json::parse(summaryJson());
    return jsonResponse(200, out);
}

Response Server::importSetup(const Request& r) {
    json j;
    try {
        j = json::parse(r.body);
    } catch (...) {
        return error(400, "not JSON");
    }
    const json files = j.value("files", json::object());
    if (!files.is_object() || files.empty()) return error(400, "no files");
    const auto& allowed = Engine::setupFiles();
    for (auto it = files.begin(); it != files.end(); ++it) {
        if (std::find(allowed.begin(), allowed.end(), it.key()) == allowed.end()) return error(400, "unexpected file " + it.key());
        if (!it.value().is_string()) return error(400, "bad file " + it.key());
    }
    // Never replace a setup that is trading here (the Auto Trader, the Odds, Gainers or Echo trader) without the phone saying so.
    const bool tradingHere = readFile(root_ + "/data/candlewick/keep_running.json").has_value() ||
                             readFile(root_ + "/data/candlewick/odds_keep_running.json").has_value() ||
                             readFile(root_ + "/data/candlewick/gainers_keep_running.json").has_value() ||
                             readFile(root_ + "/data/candlewick/echo_keep_running.json").has_value();
    if (tradingHere && !j.value("replace", false))
        return error(409, "the VPS is trading right now; stop it there first, or replace its setup");

    restarting_ = true;
    logInfo("server: taking over the setup from a phone (" + std::to_string(files.size()) + " files); restarting");
    Engine::get().shutdown();  // first: it saves its own files on the way out
    for (auto it = files.begin(); it != files.end(); ++it) {
        std::string path = root_ + "/" + it.key();
        mkdirs(path.substr(0, path.rfind('/')));
        const bool secret = it.key().find("keys.json") != std::string::npos || it.key().find("config.json") != std::string::npos;
        if (!writeFile(path, it.value().get<std::string>(), secret)) {
            logError("server: cannot write " + path);
            // Restart anyway: the engine starts with what is there.
        }
    }
    // What was not running on the phone does not run here either. The Odds, Gainers and Echo
    // traders' saved markets and trades stay: started again, each manages the trades it opened.
    if (!files.contains("data/candlewick/keep_running.json")) std::remove((root_ + "/data/candlewick/keep_running.json").c_str());
    for (const char* f : {"data/candlewick/odds_keep_running.json", "data/candlewick/gainers_keep_running.json",
                          "data/candlewick/echo_keep_running.json"})
        if (!files.contains(f)) std::remove((root_ + "/" + f).c_str());
    Response res = jsonResponse(200, {{"ok", true}, {"restarting", true}});
    res.close = true;
    std::vector<std::string> args = argv_;
    res.after = [args] {
        // A fresh process loads the new files: the engine is built to start once per process.
        std::vector<char*> argv;
        for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        std::fflush(nullptr);
        ::execv("/proc/self/exe", argv.data());
        logError("server: could not restart itself; exiting so the service manager starts it again");
        std::_Exit(75);
    };
    return res;
}

}  // namespace cw::server
