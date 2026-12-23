// The Flow strategy as a trader: EchoTrader's money, order and restart handling with the targets of
// flow.hpp and learned.hpp, on data from Bybit's public API only.
#pragma once

#include <memory>
#include <mutex>

#include "auto/echo_trader.hpp"
#include "auto/flow.hpp"

namespace cw::flow {

// 4-hour candles of every market and funding of the liquid ones, 300 days; with `learned` also what the learned
// engine reads (auto/hours.hpp). What is closed is kept in dataDir()/flow_cache.bin and hours_cache.bin, so only the
// first download is big. One at a time: a second caller waits and then finds it in the cache.
EchoMarketData download(const bybit::Rest& rest, const Params& prm, bool learned, const std::atomic<bool>* cancel,
                        const std::function<void(int, int)>& progress);

// Targets of the whole strategy at the decision d.hours was read for: the daily book and the learned engines through one
// optimiser, together at the target volatility. `skip` as in computeTargets.
echo::Targets mixTargets(const EchoMarketData& d, const Params& prm, const std::set<std::string>& skip);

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
