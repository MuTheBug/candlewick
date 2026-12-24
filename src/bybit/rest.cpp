#include "bybit/rest.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <thread>

#include "core/util.hpp"
#include "net/crypto.hpp"
#include "net/http.hpp"

namespace cw::bybit {

Endpoints endpointsFor(TradeEnv env) {
    const std::string tradeRest = "https://api.bybit.com";
    // Public market data (charts, tickers, history) can come from another host, e.g.
    // api.bytick.com, Bybit's alternative domain where api.bybit.com is blocked.
    // Orders always go to Bybit's own trading API.
    const char* restOverride = std::getenv("CANDLEWICK_BYBIT_REST");
    const char* wsOverride = std::getenv("CANDLEWICK_BYBIT_WS");
    const std::string mainRest = restOverride && *restOverride ? restOverride : tradeRest;
    const std::string mainWs = wsOverride && *wsOverride ? wsOverride : "wss://stream.bybit.com/v5/public/";
    switch (env) {
        case TradeEnv::Paper: return {mainRest, mainWs, ""};
        // Bybit's demo trading mirrors mainnet prices, so charts stay on mainnet.
        case TradeEnv::Demo: return {mainRest, mainWs, "https://api-demo.bybit.com"};
        // Testnet has its own (different) prices, so charts must come from testnet too.
        case TradeEnv::Testnet:
            return {"https://api-testnet.bybit.com", "wss://stream-testnet.bybit.com/v5/public/",
                    "https://api-testnet.bybit.com"};
        case TradeEnv::Live: return {mainRest, mainWs, tradeRest};
    }
    return {mainRest, mainWs, ""};
}

std::string Result::describe() const {
    if (ok) return "OK";
    if (!error.empty()) return error;
    return "retCode " + std::to_string(retCode) + ": " + retMsg;
}

Rest::Rest(std::string baseUrl) : base_(std::move(baseUrl)) {}

void Rest::setKeys(ApiKeys keys) {
    std::lock_guard lock(keysMu_);
    keys_ = std::move(keys);
}

bool Rest::hasKeys() const {
    std::lock_guard lock(keysMu_);
    return keys_.valid();
}

std::string Rest::buildQuery(const Query& q) {
    std::string s;
    for (const auto& [k, v] : q) {
        if (!s.empty()) s += '&';
        // Bybit's page cursors come with their special characters encoded and go back as they came.
        const bool encoded = k == "cursor" && v.find('%') != std::string::npos;
        s += k + '=' + (encoded ? v : urlEncode(v));
    }
    return s;
}

Result Rest::finish(const HttpResponse& r) const {
    Result res;
    if (!r.error.empty()) {
        res.error = "network: " + r.error;
        return res;
    }
    try {
        json j = json::parse(r.body);
        res.retCode = j.value("retCode", -1);
        res.retMsg = j.value("retMsg", std::string());
        if (j.contains("result")) res.result = j["result"];
        res.ok = r.status == 200 && res.retCode == 0;
        if (!res.ok && res.retCode == -1) res.error = "HTTP " + std::to_string(r.status);
    } catch (const std::exception&) {
        res.error = "HTTP " + std::to_string(r.status) + ": unexpected response";
        if (r.status == 403) res.error += " (access denied - Bybit blocks some regions/IPs)";
    }
    return res;
}

std::vector<std::string> Rest::authHeaders(const std::string& payload) const {
    ApiKeys k;
    {
        std::lock_guard lock(keysMu_);
        k = keys_;
    }
    std::string ts = std::to_string(nowMillis() + timeOffsetMs_.load());
    std::string sign = hmacSha256Hex(k.secret, signPayload(ts, k.key, recvWindow_, payload));
    return {
        "X-BAPI-API-KEY: " + k.key,
        "X-BAPI-TIMESTAMP: " + ts,
        "X-BAPI-RECV-WINDOW: " + recvWindow_,
        "X-BAPI-SIGN: " + sign,
        "Content-Type: application/json",
    };
}

bool refused(const std::string& err) { return err.rfind("HTTP 403", 0) == 0; }

bool ask(const Stopped& stopped, std::string& err, const std::function<void()>& request) {
    err = "stopped";
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (stopped && stopped()) return false;
        err.clear();
        request();
        if (err.empty()) return true;
        if (refused(err)) return false;
        for (int ms = 0; ms < 500 * (attempt + 1); ms += 50) {
            if (stopped && stopped()) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
    return false;
}

// Bybit shuts out an address that asks more than 600 times in 5 seconds: at most 60 a second, all threads together.
static void pace() {
    static std::mutex mu;
    static double next = 0;
    double wait = 0;
    {
        std::lock_guard lock(mu);
        const double now = monoSeconds(), slot = std::max(next, now);
        next = slot + 1.0 / 60;
        wait = slot - now;
    }
    if (wait > 0) std::this_thread::sleep_for(std::chrono::duration<double>(wait));
}

Result Rest::publicGet(const std::string& path, const Query& q) const {
    pace();
    std::string qs = buildQuery(q);
    std::string url = base_ + path + (qs.empty() ? "" : "?" + qs);
    return finish(httpRequest("GET", url));
}

Result Rest::privateGet(const std::string& path, const Query& q) const {
    if (!hasKeys()) {
        Result r;
        r.error = "API key/secret not set";
        return r;
    }
    std::string qs = buildQuery(q);
    std::string url = base_ + path + (qs.empty() ? "" : "?" + qs);
    return finish(httpRequest("GET", url, authHeaders(qs)));
}

Result Rest::privatePost(const std::string& path, const json& body) const {
    if (!hasKeys()) {
        Result r;
        r.error = "API key/secret not set";
        return r;
    }
    std::string payload = body.dump();
    return finish(httpRequest("POST", base_ + path, authHeaders(payload), payload));
}

void Rest::syncTime() {
    int64_t before = nowMillis();
    Result r = publicGet("/v5/market/time");
    int64_t after = nowMillis();
    if (!r.ok) return;
    std::string nano = str(r.result, "timeNano");
    if (nano.size() < 7) return;
    int64_t serverMs = std::stoll(nano.substr(0, nano.size() - 6));
    timeOffsetMs_ = serverMs - (before + after) / 2;
}

std::vector<Candle> Rest::klines(Category cat, const std::string& symbol, const std::string& interval, int64_t endMs,
                                 int limit, std::string* err) const {
    Query q = {{"category", categoryApi(cat)}, {"symbol", symbol}, {"interval", interval},
               {"limit", std::to_string(limit)}};
    if (endMs > 0) q.push_back({"end", std::to_string(endMs)});
    Result r = publicGet("/v5/market/kline", q);
    if (!r.ok) {
        if (err) *err = r.describe();
        return {};
    }
    return parseKlineList(r.result.value("list", json::array()));
}

std::vector<Instrument> Rest::instruments(Category cat, std::string* err) const {
    std::vector<Instrument> out;
    std::string cursor;
    for (int page = 0; page < 20; ++page) {
        Query q = {{"category", categoryApi(cat)}, {"limit", "1000"}};
        if (!cursor.empty()) q.push_back({"cursor", cursor});
        Result r = publicGet("/v5/market/instruments-info", q);
        if (!r.ok) {
            if (err) *err = r.describe();
            break;
        }
        for (const auto& item : r.result.value("list", json::array())) {
            Instrument ins = parseInstrument(item);
            if (ins.status == "Trading") out.push_back(std::move(ins));
        }
        cursor = str(r.result, "nextPageCursor");
        if (cursor.empty()) break;
    }
    return out;
}

std::vector<std::pair<double, double>> Rest::fundingHistory(const std::string& symbol, int64_t startMs, int64_t endMs,
                                                            std::string* err) const {
    std::vector<std::pair<double, double>> out;
    int64_t end = endMs;
    // There is at most one an hour.
    const size_t limit = static_cast<size_t>(std::clamp<int64_t>((endMs - startMs) / 3600000 + 2, 1, 200));
    for (int page = 0; page < 40 && end > startMs; ++page) {
        Result r = publicGet("/v5/market/funding/history", {{"category", "linear"},
                                                            {"symbol", symbol},
                                                            {"endTime", std::to_string(end)},
                                                            {"limit", std::to_string(limit)}});
        if (!r.ok) {
            if (err) *err = r.describe();
            break;
        }
        auto list = r.result.value("list", json::array());
        if (list.empty()) break;
        int64_t oldest = end;
        for (const auto& item : list) {
            double ts = num(item, "fundingRateTimestamp");
            if (ts >= static_cast<double>(startMs)) out.push_back({ts / 1000.0, num(item, "fundingRate")});
            oldest = std::min(oldest, static_cast<int64_t>(ts));
        }
        if (list.size() < limit) break;
        end = oldest - 1;
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first == b.first; }), out.end());
    return out;
}

std::vector<std::pair<double, double>> Rest::premiumIndex(const std::string& symbol, const std::string& interval, int64_t endMs,
                                                          int limit, std::string* err) const {
    Result r = publicGet("/v5/market/premium-index-price-kline", {{"category", "linear"},
                                                                  {"symbol", symbol},
                                                                  {"interval", interval},
                                                                  {"end", std::to_string(endMs)},
                                                                  {"limit", std::to_string(limit)}});
    if (!r.ok) {
        if (err) *err = r.describe();
        return {};
    }
    return parsePremiumList(r.result.value("list", json::array()));
}

std::vector<std::pair<double, double>> Rest::hourly(const std::string& path, Query q, int limit, int64_t startMs, int64_t endMs, std::string* err,
                                                    const std::function<double(const json&)>& value) const {
    std::vector<std::pair<double, double>> out;
    q.push_back({"limit", std::to_string(limit)});
    for (int64_t end = endMs; end >= startMs;) {
        const int64_t start = std::max(startMs, end - (limit - 1) * int64_t{3600000});
        Query page = q;
        page.push_back({"startTime", std::to_string(start)});
        page.push_back({"endTime", std::to_string(end)});
        const Result r = publicGet(path, page);
        if (!r.ok) {
            if (err) *err = r.describe();
            break;
        }
        // A page without any is a gap, not the beginning.
        for (const auto& item : r.result.value("list", json::array())) {
            const double ts = num(item, "timestamp");
            if (ts >= static_cast<double>(start) && ts <= static_cast<double>(end)) out.push_back({ts / 1000.0, value(item)});
        }
        end = start - 3600000;
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first == b.first; }), out.end());
    return out;
}

std::vector<std::pair<double, double>> Rest::openInterest(const std::string& symbol, int64_t startMs, int64_t endMs, std::string* err) const {
    return hourly("/v5/market/open-interest", {{"category", "linear"}, {"symbol", symbol}, {"intervalTime", "1h"}}, 200, startMs, endMs, err,
                  [](const json& x) { return num(x, "openInterest"); });
}

std::vector<std::pair<double, double>> Rest::accountRatio(const std::string& symbol, int64_t startMs, int64_t endMs, std::string* err) const {
    return hourly("/v5/market/account-ratio", {{"category", "linear"}, {"symbol", symbol}, {"period", "1h"}}, 500, startMs, endMs, err,
                  [](const json& x) {
                      const double buy = num(x, "buyRatio"), sell = num(x, "sellRatio");
                      return buy > 0 && sell > 0 ? buy / sell : kNaN;
                  });
}

std::vector<Ticker> Rest::tickers(Category cat, std::string* err) const {
    std::vector<Ticker> out;
    Result r = publicGet("/v5/market/tickers", {{"category", categoryApi(cat)}});
    if (!r.ok) {
        if (err) *err = r.describe();
        return out;
    }
    for (const auto& item : r.result.value("list", json::array())) {
        Ticker t;
        mergeTicker(item, t);
        out.push_back(std::move(t));
    }
    return out;
}

}  // namespace cw::bybit
