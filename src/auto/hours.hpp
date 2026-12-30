// What the learned engine (auto/learned.hpp) reads, from Bybit's public API: hourly candles of every coin it looked at in
// the last 240 days, and of those it looked at lately also funding, premium index and 150 days of open interest and of
// accounts that are long. The first download takes some minutes; then only new hours are read.
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "auto/flow.hpp"
#include "auto/learned.hpp"
#include "bybit/rest.hpp"

namespace cw::learned {

// The coins to read for a decision, from the daily history: those it looks at on any day of the window. Which days those
// are and the turnover are filled in, not the hours.
std::vector<Coin> coinsFor(const flow::Panel& p, double at);

// Empty when a decision for `at` can be made, or why not. By Bybit's clock, whatever this device's says: `early` when the hour before
// `at` is still running there (Market::early); once it has closed, the funding paid at `at` has to be published first (waited for ten
// minutes at most).
std::string notReady(const bybit::Rest& rest, double at, bool& early);

struct Hours {
    std::shared_ptr<const Market> market;  // null with an error
    std::set<std::string> failed;          // bases whose new hours did not come: they end earlier
    int noCrowd = 0;                       // coins whose open interest or accounts did not come: the engine does without
    std::string error;
    bool whole() const { return failed.empty() && noCrowd == 0; }
};
// `instruments`: by base. Known hours are kept in dataDir()/hours_cache.bin, those of the day in hours_today.bin. `early`: the last hour
// is still running; it is read as it stands, and again next time.
Hours download(const bybit::Rest& rest, std::vector<Coin> coins, const std::map<std::string, Instrument>& instruments, double at, bool early,
               const std::atomic<bool>* cancel, const std::function<void(int, int)>& progress);

// ---- Exposed for the tests.

// What is known of a coin, and until which hour (since 1970) each kind was read; 0: never.
struct Known {
    Coin hours;  // its columns, over the window of the Cache, and its highest price before that
    long candles = 0, funding = 0, premium = 0, crowd = 0;
    bool top = false;  // that price was asked for
};

// The hours known of all coins, all over the same window.
class Cache {
public:
    long first = 0, end = 0;             // hours since 1970; the first one from 00:00 UTC
    std::map<std::string, Known> coins;  // by symbol

    // To another window: the highs that fall out in front go into `top`, what is new is not known.
    void slide(long to, long until);
    // Two files, so that not everything is written every hour: `path`, once a day, and `path2`, the hours since.
    static Cache load(const std::string& path, const std::string& path2, const std::string& host);
    // `changed`: the first hour that is new or was read again.
    bool save(const std::string& path, const std::string& path2, const std::string& host, long changed);

private:
    bool read(const std::string& path, const std::string& host, bool rest);
    bool write(const std::string& path, const std::string& host, long from) const;
    int64_t stamp_ = 0;               // of the first file; the second belongs to it
    long wholeFirst_ = 0, wholeEnd_ = 0;  // the window it holds
};

}  // namespace cw::learned
