// The Flow strategy as a daily trader: EchoTrader's money, order and restart handling with
// flow.hpp's targets, on data from Bybit's public API only.
#pragma once

#include <memory>
#include <mutex>

#include "auto/echo_trader.hpp"
#include "auto/flow.hpp"

namespace cw::flow {

// 4-hour candles of every market and funding of the liquid ones, 300 days. Closed days are
// kept in dataDir()/flow_cache.bin, so only the first download is big. One at a time: a second
// caller waits and then finds the days in the cache.
EchoMarketData download(const bybit::Rest& rest, const Params& prm, const std::atomic<bool>* cancel,
                        const std::function<void(int, int)>& progress);

// Exposed for the tests.
std::string packCache(const std::string& host, const std::map<std::string, Days>& coins);
std::map<std::string, Days> unpackCache(const std::string& host, const std::string& bytes);  // empty when it does not fit

Params paramsFrom(const EchoSettings& s);
BookStrategy book();

// The paper comparison: the strategy with and without its short guard, side by side on paper
// accounts of their own, at normal risk on the same data and prices.
inline constexpr double kCompareMoney = 2000;
struct SharedDownload {
    std::mutex mu;
    double at = -1e9;  // monotonic seconds
    EchoMarketData data;
};
BookStrategy comparisonBook(bool guard, std::shared_ptr<SharedDownload> shared);
EchoSettings comparisonSettings(bool guard);

}  // namespace cw::flow
