// How much of each day's volume was bought and sold at market on USDT perpetuals, from Binance: what
// the order-flow book of the Echo trader reads (auto/echo.hpp). Bybit's candles do not say who
// crossed the spread; Binance's do ("taker buy volume").
//
// Two public sources, no key needed:
//   1. Binance's futures candles (fapi.binance.com), up to the day that just closed. Binance blocks
//      some countries and data centres.
//   2. Its public archive (data.binance.vision), open where the first is not. A day's file is posted
//      8 to 11 hours after the day closes, so right after 00:00 UTC it is one day behind.
// What was downloaded is kept on disk (flow_days.txt), so a later run asks only for the new days.
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::flow {

struct Day {
    double t = 0;      // 00:00 UTC, unix seconds
    double share = 0;  // (bought at market - sold at market) / volume, -1 .. +1; NaN on a day without trades
    double close = 0;
};

struct Hosts {
    std::string api = "https://fapi.binance.com";
    std::string archive = "https://data.binance.vision";
};
// The hosts above, or CANDLEWICK_BINANCE_REST / CANDLEWICK_BINANCE_ARCHIVE when set (a mirror, a test server).
Hosts defaultHosts();

struct Data {
    std::map<std::string, std::vector<Day>> coins;  // Bybit's base name -> its days, ascending
    std::string source;   // where the new days came from: "Binance", "Binance's archive", or "" when none were needed or found
    double newest = 0;    // the last day most of the coins have (00:00 UTC, unix seconds); 0 without data
    int unlisted = 0;     // coins Binance does not trade
    int failed = 0;       // coins whose new days could not be downloaded
    std::string error;    // why no new days came (the coins still hold what was kept)
};

// The market-buy shares of these coins over the `days` days ending on `lastDay` (the day that closed
// last, 00:00 UTC). `bars`: each coin's closed daily bars on Bybit, by base name; a coin is taken from
// Binance only when its closes there match (up to a power of ten, for names like 1000PEPE).
// `progress` gets "done of total"; `path` is the file the days are kept in ("" = the default).
Data download(const std::map<std::string, std::vector<Candle>>& bars, double lastDay, int days,
              const std::atomic<bool>* cancel = nullptr, const std::function<void(int, int)>& progress = {},
              const Hosts& hosts = defaultHosts(), const std::string& path = {});

std::string keptPath();

// Pieces of download(), for the tests.
std::vector<std::string> binanceNames(const std::string& base);  // symbols to try, likeliest first
std::vector<Day> parseKlinesJson(const std::string& body, std::string* err);
std::vector<Day> parseKlinesCsv(const std::string& csv);
std::string unzipFirst(const std::string& zip, std::string* err);  // the first file of a zip archive
bool sameCoin(const std::vector<Candle>& bybit, const std::vector<Day>& binance);

}  // namespace cw::flow
