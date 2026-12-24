// Bybit V5 REST client: public market data plus signed private calls.
// All methods block, so call them from a Worker thread.
#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "bybit/parse.hpp"
#include "core/types.hpp"

namespace cw {
struct HttpResponse;
}

namespace cw::bybit {

struct ApiKeys {
    std::string key;
    std::string secret;
    bool valid() const { return !key.empty() && !secret.empty(); }
};

// Where each environment's market data and trading endpoints live.
struct Endpoints {
    std::string marketRest;  // public REST
    std::string marketWs;    // public WS prefix; the category is appended
    std::string tradeRest;   // private REST (empty for paper)
};

Endpoints endpointsFor(TradeEnv env);

struct Result {
    bool ok = false;
    int retCode = -1;
    std::string retMsg;
    json result;
    std::string error;  // human-readable failure reason when !ok

    std::string describe() const;
};

using Query = std::vector<std::pair<std::string, std::string>>;

// Bybit refuses this address: too many requests (for some minutes), or a region it does not serve.
bool refused(const std::string& err);

// Makes a request (which sets err when it fails) up to three times, waiting longer each time. Not again when Bybit
// refuses the address: asking on only makes that last. And not at all once `stopped` says so.
using Stopped = std::function<bool()>;
bool ask(const Stopped& stopped, std::string& err, const std::function<void()>& request);

class Rest {
public:
    explicit Rest(std::string baseUrl);

    const std::string& baseUrl() const { return base_; }
    void setKeys(ApiKeys keys);
    bool hasKeys() const;

    Result publicGet(const std::string& path, const Query& q = {}) const;
    Result privateGet(const std::string& path, const Query& q = {}) const;
    Result privatePost(const std::string& path, const json& body) const;

    // Measures the offset between the local clock and Bybit's so signed
    // requests are not rejected for a skewed timestamp (retCode 10002).
    void syncTime();

    // Typed public helpers.
    std::vector<Candle> klines(Category cat, const std::string& symbol, const std::string& interval,
                               int64_t endMs, int limit, std::string* err) const;
    std::vector<Instrument> instruments(Category cat, std::string* err) const;
    std::vector<Ticker> tickers(Category cat, std::string* err) const;
    // Funding rate history (unix seconds, rate), oldest first, for [startMs, endMs].
    std::vector<std::pair<double, double>> fundingHistory(const std::string& symbol, int64_t startMs, int64_t endMs,
                                                          std::string* err) const;
    // Bars of the premium index (how far the perpetual trades from its index): start in unix seconds, and the
    // mean of its open, high, low and close. Oldest first, up to endMs.
    std::vector<std::pair<double, double>> premiumIndex(const std::string& symbol, const std::string& interval, int64_t endMs,
                                                        int limit, std::string* err) const;
    // Open interest in coins, and accounts that are long for each one that is short, both once an hour: stamp in unix
    // seconds and value, oldest first, for [startMs, endMs].
    std::vector<std::pair<double, double>> openInterest(const std::string& symbol, int64_t startMs, int64_t endMs, std::string* err) const;
    std::vector<std::pair<double, double>> accountRatio(const std::string& symbol, int64_t startMs, int64_t endMs, std::string* err) const;

private:
    // Such a series, in stretches of `limit` hours from the newest back; it ends where there is nothing older.
    std::vector<std::pair<double, double>> hourly(const std::string& path, Query q, int limit, int64_t startMs, int64_t endMs, std::string* err,
                                                  const std::function<double(const json&)>& value) const;
    static std::string buildQuery(const Query& q);
    Result finish(const cw::HttpResponse& r) const;
    std::vector<std::string> authHeaders(const std::string& payload) const;

    std::string base_;
    mutable std::mutex keysMu_;
    ApiKeys keys_;
    std::atomic<int64_t> timeOffsetMs_{0};
    std::string recvWindow_ = "10000";
};

}  // namespace cw::bybit
