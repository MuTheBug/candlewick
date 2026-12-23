// What the learned engines (auto/learned.hpp) read, from Bybit's public API: 200 days of hourly candles, funding and
// premium index of the coins they look at, and 150 days of open interest and of the share of accounts that are long. The
// first download takes some minutes; then only new hours are read.
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "auto/learned.hpp"
#include "bybit/rest.hpp"

namespace cw::learned {

// The coins to read for a decision, from the daily history: the kWide of each day of the window, and those the daily
// book can have held in the 90 days worked out again. Who was one of the kTop and of the kWide and the turnover are filled
// in, not the hours.
std::vector<Coin> coinsFor(const flow::Panel& p, double at, const flow::Params& prm);

// The hour before `at` has closed on Bybit, whatever this device's clock says, and the funding paid at `at` is published
// (waited for ten minutes at most). Empty, or why not.
std::string notClosedYet(const bybit::Rest& rest, double at);

struct Hours {
    std::shared_ptr<const Market> market;  // null with an error
    std::set<std::string> failed;          // bases whose new hours did not come: they end earlier
    int noCrowd = 0;                       // coins whose open interest or accounts did not come: the engine does without
    std::string error;
};
// Known hours are kept in dataDir()/hours_cache.bin.
Hours download(const bybit::Rest& rest, std::vector<Coin> coins, const std::map<std::string, std::string>& symbols, double at,
               const std::atomic<bool>* cancel, const std::function<void(int, int)>& progress);

// Exposed for the tests. Coins by symbol, their windows ending at `end` (hours since 1970); empty when the file does not fit.
bool saveHours(const std::string& path, const std::string& host, long end, const std::map<std::string, const Coin*>& coins);
std::map<std::string, Coin> loadHours(const std::string& path, const std::string& host, long* end);
void slideHours(Coin& c, long by);  // moves the window on by so many hours; what is new is not known

}  // namespace cw::learned
