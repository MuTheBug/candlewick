#include "auto/hours.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <thread>

#include "auto/series.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw::learned {

namespace {

using series::Vec;

constexpr char kMagic[] = "CWHOURS3";
constexpr uint32_t kWhole = 0x40045;  // at the end of a file that was written whole
constexpr int kThreads = 16;          // most of the time is spent waiting for answers
constexpr long kAgain = 2;            // the last known hours are read again, should they not have been final
constexpr long kOut = 2;              // a coin it no longer looks at is read on for so many hours: until it is out of the positions
constexpr long kToday = 8;            // so many hours before its own the second file begins
constexpr long kLately = 92;          // days: the coins looked at in these need more than candles
// From this hour of the window on: the engine looks no further back in the funding and in the premium index.
constexpr long kFundingFrom = 2100, kPremiumFrom = 3520;

std::string cachePath() { return dataDir() + "/hours_cache.bin"; }
std::string todayPath() { return dataDir() + "/hours_today.bin"; }

long hourOf(double t) { return static_cast<long>(std::floor(t / 3600 + 1e-6)); }

// The columns of a coin; the last one goes by bars of kBar hours.
template <class C>
auto columns(C& c) {
    return std::array{&c.close, &c.high, &c.low, &c.turnover, &c.funding, &c.interest, &c.accounts, &c.premium};
}
constexpr size_t kPremium = 7;
size_t lengthOf(size_t column, long hours) { return static_cast<size_t>(column < kPremium ? hours : hours / kBar); }

// Its hourly candles until `until`. False when Bybit did not answer.
bool readCandles(const bybit::Rest& rest, const std::string& symbol, Known& k, long first, long until, long& changed, const bybit::Stopped& stopped,
                 std::string& err) {
    Coin& c = k.hours;
    const long from = std::max(first, k.candles - kAgain);
    for (long last = until; last > from;) {
        const int want = static_cast<int>(std::min(last - from, 1000L));
        std::vector<Candle> bars;
        if (!bybit::ask(stopped, err, [&] { bars = rest.klines(Category::Linear, symbol, "60", static_cast<int64_t>(last) * 3600000 - 1, want, &err); })) return false;
        for (const Candle& b : bars) {
            const long h = hourOf(b.t) - first;
            if (h < 0 || h >= static_cast<long>(c.close.size()) || !(b.c > 0) || !(b.turnover > 0)) continue;  // no trade in it: no price
            const auto i = static_cast<size_t>(h);
            c.close[i] = static_cast<float>(b.c);
            c.high[i] = static_cast<float>(b.h);
            c.low[i] = static_cast<float>(b.l);
            c.turnover[i] = static_cast<float>(b.turnover);
        }
        if (static_cast<int>(bars.size()) < want) break;  // it was listed here
        last = std::min(last - 1, hourOf(bars.front().t));
    }
    changed = std::min(changed, from);
    k.candles = until;
    return true;
}

// Its highest price before the window, from monthly candles. The month the window begins in counts whole: that is long
// before the first decision worked out again.
bool readTop(const bybit::Rest& rest, const std::string& symbol, Known& k, long first, const bybit::Stopped& stopped, std::string& err) {
    std::vector<Candle> bars;
    if (!bybit::ask(stopped, err, [&] { bars = rest.klines(Category::Linear, symbol, "M", static_cast<int64_t>(first) * 3600000 - 1, 200, &err); })) return false;
    k.hours.top = 0;
    for (const Candle& b : bars)
        if (hourOf(b.t) < first) k.hours.top = std::max(k.hours.top, static_cast<float>(b.h));
    return k.top = true;
}

// The funding paid until `until`: paid at 08:00 it belongs to the hour that ends there, as in the data the models learned
// from. Asked for only when some was due.
bool readFunding(const bybit::Rest& rest, const std::string& symbol, Known& k, long first, long until, int everyMinutes, long& changed,
                 const bybit::Stopped& stopped, std::string& err) {
    Coin& c = k.hours;
    for (long h = std::max(first, k.funding); h < until; ++h)
        if (float& x = c.funding[static_cast<size_t>(h - first)]; std::isnan(x)) x = 0;
    const long every = std::max(everyMinutes / 60, 1);
    if (until / every <= k.funding / every) return true;
    const long from = std::max(first + kFundingFrom, k.funding - kAgain);
    if (from >= until) return true;
    std::vector<std::pair<double, double>> rates;
    if (!bybit::ask(stopped, err, [&] { rates = rest.fundingHistory(symbol, static_cast<int64_t>(from) * 3600000 + 1, static_cast<int64_t>(until) * 3600000 + 59999, &err); }))
        return false;
    std::fill(c.funding.begin() + (from - first), c.funding.begin() + (until - first), 0.f);
    for (const auto& [t, rate] : rates) {
        const long h = hourOf(t) - 1;
        if (h >= from && h < until) c.funding[static_cast<size_t>(h - first)] += static_cast<float>(rate);
    }
    changed = std::min(changed, from);
    k.funding = until;
    return true;
}

// Its premium index, bar by bar.
bool readPremium(const bybit::Rest& rest, const std::string& symbol, Known& k, long first, long until, long& changed, const bybit::Stopped& stopped, std::string& err) {
    const long last = until / kBar * kBar, from = std::max(first + kPremiumFrom, k.premium - kBar);
    if (last <= k.premium || last <= from) return true;
    std::vector<std::pair<double, double>> bars;
    if (!bybit::ask(stopped, err, [&] { bars = rest.premiumIndex(symbol, "240", static_cast<int64_t>(last) * 3600000 - 1, static_cast<int>((last - from) / kBar), &err); }) &&
        err.rfind("retCode 10001", 0) != 0)  // that one means it has none
        return false;
    for (const auto& [t, x] : bars)
        if (const long b = (hourOf(t) - first) / kBar; hourOf(t) >= first && b < static_cast<long>(k.hours.premium.size())) k.hours.premium[static_cast<size_t>(b)] = static_cast<float>(x);
    changed = std::min(changed, from);
    k.premium = last;
    return true;
}

// Its open interest and the accounts that are long. An hour's number is the one stamped as it ended; the engine reads
// them an hour late, so the last one is not asked for.
bool readCrowd(const bybit::Rest& rest, const std::string& symbol, Known& k, long first, long until, long& changed, const bybit::Stopped& stopped, std::string& err) {
    Coin& c = k.hours;
    const long from = std::max({first, until - kCrowdHours, k.crowd - kAgain, hourOf(c.listed)}), last = until - 1;
    if (last <= k.crowd || from >= last) return true;
    const int64_t startMs = static_cast<int64_t>(from + 1) * 3600000, endMs = static_cast<int64_t>(last) * 3600000;
    for (auto* column : {&c.interest, &c.accounts}) {
        std::vector<std::pair<double, double>> x;
        const auto request = [&] { x = column == &c.interest ? rest.openInterest(symbol, startMs, endMs, &err) : rest.accountRatio(symbol, startMs, endMs, &err); };
        if (!bybit::ask(stopped, err, request) && err.rfind("retCode 10001", 0) != 0) return false;  // that one means it has none
        for (const auto& [t, v] : x) {
            const long h = static_cast<long>(std::floor(t / 3600 + 0.5)) - 1 - first;
            if (h >= 0 && h < static_cast<long>(column->size()) && v > 0) (*column)[static_cast<size_t>(h)] = static_cast<float>(v);
        }
    }
    changed = std::min(changed, from);
    k.crowd = last;
    return true;
}

}  // namespace

std::vector<Coin> coinsFor(const flow::Panel& p, double at) {
    std::vector<Coin> out;
    if (p.rows() == 0) return out;
    Market m;
    m.at = at;
    const size_t N = p.coins.size(), T = p.rows(), D = (m.hours() + 23) / 24;
    std::vector<Vec> adv(N), age(N);
    for (size_t j = 0; j < N; ++j) {
        Vec q(T);
        double days = std::isnan(p.close[j][0]) ? 0 : 1000;  // listed before the history starts: old enough for all
        for (size_t t = 0; t < T; ++t) {
            q[t] = p.turnover[j][t] > 0 ? p.turnover[j][t] : kNaN;
            days += !std::isnan(p.close[j][t]) || p.turnover[j][t] > 0;  // the day it was listed counts, however late
            age[j].push_back(days);
        }
        adv[j] = series::rolling(q, 30, 5, series::median);
        for (double& x : adv[j]) x = std::isnan(x) ? 0 : x;
    }
    const long day0 = static_cast<long>(std::floor(p.days.front() / 86400 + 1e-6));
    const auto rowOf = [&](size_t d) { return m.first() / 24 + static_cast<long>(d) - 1 - day0; };  // what was known when a day of the window began
    std::vector<std::vector<char>> member(N, std::vector<char>(D, 0));
    std::vector<char> wanted(N, 0);
    std::vector<size_t> in;
    for (size_t d = 0; d < D; ++d) {
        const long row = rowOf(d);
        if (row < 0 || row >= static_cast<long>(T)) continue;
        const auto t = static_cast<size_t>(row);
        in.clear();
        for (size_t j = 0; j < N; ++j)
            if (age[j][t] >= kMinAge && adv[j][t] >= kLooked) in.push_back(j);
        std::stable_sort(in.begin(), in.end(), [&](size_t a, size_t b) { return adv[a][t] > adv[b][t]; });
        for (size_t k = 0; k < in.size() && k < static_cast<size_t>(kTop); ++k) member[in[k]][d] = wanted[in[k]] = 1;
    }
    for (size_t j = 0; j < N; ++j) {
        if (!wanted[j] && p.coins[j] != "BTC" && p.coins[j] != "ETH") continue;  // these two are always needed
        Coin c;
        c.base = p.coins[j];
        c.member = std::move(member[j]);
        for (size_t d = 0; d < D; ++d) {
            const long row = rowOf(d);
            c.adv.push_back(row >= 0 && row < static_cast<long>(T) ? adv[j][static_cast<size_t>(row)] : 0.0);
        }
        out.push_back(std::move(c));
    }
    return out;
}

std::string notReady(const bybit::Rest& rest, double at, bool& early) {
    std::string err;
    const auto bars = rest.klines(Category::Linear, "BTCUSDT", "60", 0, 2, &err);
    if (!err.empty()) return "Bybit did not answer: " + err;
    if (bars.empty() || bars.back().t < at - 3601) return "the last hour has not begun on Bybit yet (is this device's clock right?)";
    early = bars.back().t < at - 1;
    if (early) return "";
    // Funding is paid at 00:00, 08:00 and 16:00 (by some coins more often) and published a little later.
    if (hourOf(at) % 8 == 0 && nowSeconds() < at + 600) {
        const auto ms = static_cast<int64_t>(at) * 1000;
        const auto paid = rest.fundingHistory("BTCUSDT", ms - 3600000, ms + 59999, &err);
        if (err.empty() && (paid.empty() || paid.back().first < at - 1)) return "the funding just paid is not published yet";
    }
    return "";
}

// ---- What is known, and its files.

// Exactly as long as needed. resize() alone doubles the room of a vector that grows by an hour, and there are thousands.
static void toLength(std::vector<float>& x, size_t n) {
    if (n > x.capacity()) x.reserve(n);
    x.resize(n, static_cast<float>(kNaN));
}

void Cache::slide(long to, long until) {
    for (auto& [symbol, k] : coins) {
        const auto x = columns(k.hours);
        const long by = to - first;
        const bool fits = by >= 0 && k.hours.high.size() == static_cast<size_t>(end - first);
        if (fits)
            for (size_t i = 0; i < std::min<size_t>(k.hours.high.size(), static_cast<size_t>(by)); ++i) k.hours.top = std::fmax(k.hours.top, k.hours.high[i]);
        for (size_t c = 0; c < x.size(); ++c) {
            const size_t n = lengthOf(c, until - to), gone = lengthOf(c, by);
            if (!fits || gone >= x[c]->size()) x[c]->clear();
            else x[c]->erase(x[c]->begin(), x[c]->begin() + static_cast<long>(gone));
            toLength(*x[c], n);
        }
        if (!fits) k.candles = k.funding = k.premium = k.crowd = 0;
        if (k.candles < to) k.top = false;  // it was not followed for a while: what was missed may have been higher
    }
    first = to;
    end = until;
}

bool Cache::write(const std::string& path, const std::string& host, long from) const {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        const auto put = [&](const auto& v) { f.write(reinterpret_cast<const char*>(&v), sizeof v); };
        const auto text = [&](const std::string& s) {
            put(static_cast<uint32_t>(s.size()));
            f.write(s.data(), static_cast<std::streamsize>(s.size()));
        };
        f.write(kMagic, sizeof kMagic);
        text(host);
        for (const long v : {static_cast<long>(stamp_), first, end, from}) put(static_cast<int64_t>(v));
        put(static_cast<uint32_t>(coins.size()));
        for (const auto& [symbol, k] : coins) {
            text(symbol);
            for (const long v : {k.candles, k.funding, k.premium, k.crowd}) put(static_cast<int64_t>(v));
            put(static_cast<uint8_t>(k.top));
            put(k.hours.top);
            const auto x = columns(k.hours);
            for (size_t c = 0; c < x.size(); ++c) {
                if (x[c]->size() != lengthOf(c, end - first)) return false;
                // Without what is not known in front and at the end.
                size_t a = lengthOf(c, from - first), b = x[c]->size();
                while (a < b && std::isnan((*x[c])[a])) ++a;
                while (b > a && std::isnan((*x[c])[b - 1])) --b;
                put(static_cast<uint32_t>(a));
                put(static_cast<uint32_t>(b - a));
                f.write(reinterpret_cast<const char*>(x[c]->data() + a), static_cast<std::streamsize>((b - a) * sizeof(float)));
            }
        }
        put(kWhole);
        f.flush();
        if (!f) {
            f.close();
            std::remove(tmp.c_str());
            return false;
        }
    }
#ifdef _WIN32
    std::remove(path.c_str());
#endif
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

bool Cache::read(const std::string& path, const std::string& host, bool rest) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    const auto get = [&](auto v) {
        f.read(reinterpret_cast<char*>(&v), sizeof v);
        return f ? v : decltype(v){};
    };
    const auto text = [&] {
        const uint32_t n = get(uint32_t{});
        std::string s(n <= 1000 ? n : 0, '\0');
        f.read(s.data(), static_cast<std::streamsize>(s.size()));
        return s;
    };
    char magic[sizeof kMagic] = {};
    f.read(magic, sizeof magic);
    if (!std::equal(magic, magic + sizeof magic, kMagic) || text() != host) return false;
    const int64_t stamp = get(int64_t{});
    const long start = static_cast<long>(get(int64_t{})), stop = static_cast<long>(get(int64_t{})), from = static_cast<long>(get(int64_t{}));
    constexpr long kMost = (kDays + 1) * 24;
    if (!f || start % 24 != 0 || from < start || stop <= from || stop - start > kMost || (rest && (stamp != stamp_ || start != first))) return false;
    stamp_ = stamp;
    first = start;
    end = stop;
    const uint32_t n = get(uint32_t{});
    for (uint32_t i = 0; i < n && f; ++i) {
        const std::string symbol = text();
        Known& k = coins[symbol];
        for (long* v : {&k.candles, &k.funding, &k.premium, &k.crowd}) *v = static_cast<long>(get(int64_t{}));
        k.top = get(uint8_t{}) != 0;
        k.hours.top = get(float{});
        const auto x = columns(k.hours);
        for (size_t c = 0; c < x.size(); ++c) {
            toLength(*x[c], lengthOf(c, end - first));
            const size_t a = get(uint32_t{}), count = get(uint32_t{});
            if (!f || a > x[c]->size() || count > x[c]->size() - a) return false;
            f.read(reinterpret_cast<char*>(x[c]->data() + a), static_cast<std::streamsize>(count * sizeof(float)));
        }
    }
    if (get(uint32_t{}) != kWhole || !f) return false;
    // Whoever is only in one of the files gets the window all the same.
    for (auto& [symbol, k] : coins) {
        const auto x = columns(k.hours);
        for (size_t c = 0; c < x.size(); ++c) toLength(*x[c], lengthOf(c, end - first));
    }
    return true;
}

Cache Cache::load(const std::string& path, const std::string& path2, const std::string& host) {
    const auto whole = [&] {
        Cache c;
        if (!c.read(path, host, false)) return Cache{};
        c.wholeFirst_ = c.first;
        c.wholeEnd_ = c.end;
        return c;
    };
    Cache c = whole();
    if (c.first && std::ifstream(path2) && !c.read(path2, host, true)) c = whole();  // the second one does not fit
    return c;
}

bool Cache::save(const std::string& path, const std::string& path2, const std::string& host, long changed) {
    if (stamp_ != 0 && first == wholeFirst_ && changed >= wholeEnd_ - kToday) return write(path2, host, std::max(first, wholeEnd_ - kToday) / kBar * kBar);
    stamp_ = nowMillis();
    if (!write(path, host, first)) return false;
    wholeFirst_ = first;
    wholeEnd_ = end;
    std::remove(path2.c_str());
    return true;
}

Hours download(const bybit::Rest& rest, std::vector<Coin> coins, const std::map<std::string, Instrument>& instruments, double at, bool early,
               const std::atomic<bool>* cancel, const std::function<void(int, int)>& progress) {
    Hours d;
    // The funding that will be paid at `at`, as announced by now.
    std::map<std::string, double> announced;
    if (early) {
        std::string err;
        const auto all = rest.tickers(Category::Linear, &err);
        if (all.empty()) {
            d.error = "could not load the funding rates" + (err.empty() ? std::string() : ": " + err);
            return d;
        }
        for (const Ticker& t : all)
            if (std::fabs(t.nextFundingTime - at) < 60) announced[t.symbol] = t.fundingRate;
    }
    Market window;
    window.at = at;
    const long first = window.first(), end = hourOf(at);
    Cache cache = Cache::load(cachePath(), todayPath(), rest.baseUrl());
    if (cache.first == 0) cache.first = cache.end = first;
    std::erase_if(cache.coins, [&](const auto& x) { return std::none_of(coins.begin(), coins.end(), [&](const Coin& c) { return instruments.at(c.base).symbol == x.first; }); });
    for (const Coin& c : coins) cache.coins.try_emplace(instruments.at(c.base).symbol);
    cache.slide(first, end);

    struct Job {
        const Instrument* ins;
        Known* known;
        long until = 0;       // it is read until then
        bool lately = false;  // looked at in the last days, so not only for its candles
        bool ok = false, read = false;
        long changed = 0;
    };
    std::vector<Job> jobs;
    for (const Coin& c : coins) {
        Job j;
        j.ins = &instruments.at(c.base);
        j.known = &cache.coins.at(j.ins->symbol);
        j.known->hours.listed = c.listed;
        const auto days = static_cast<long>(c.member.size());
        long last = days - 1;
        while (last >= 0 && !c.member[static_cast<size_t>(last)]) --last;
        const bool major = c.base == "BTC" || c.base == "ETH";
        j.until = major ? end : std::min(end, first + (last + 1) * 24 + kOut);
        j.lately = major || last >= days - kLately;
        j.changed = end;
        jobs.push_back(j);
    }
    std::atomic<int> noCrowd{0};
    std::atomic<size_t> next{0}, done{0};
    std::atomic<bool> refused{false};
    std::mutex pmu;
    const bybit::Stopped stopped = [&] { return refused.load() || (cancel && cancel->load()); };
    const auto work = [&] {
        for (size_t q; (q = next++) < jobs.size();) {
            if (stopped()) return;
            Job& j = jobs[q];
            Known& k = *j.known;
            const std::string& symbol = j.ins->symbol;
            std::string err;
            const long whole = early && j.until == end ? end - 1 : j.until;  // its hours that are over
            j.ok = (k.candles >= j.until || readCandles(rest, symbol, k, first, j.until, j.changed, stopped, err)) &&
                   (k.top || readTop(rest, symbol, k, first, stopped, err)) &&
                   (!j.lately || (readFunding(rest, symbol, k, first, whole, j.ins->fundingMinutes, j.changed, stopped, err) &&
                                  readPremium(rest, symbol, k, first, whole, j.changed, stopped, err)));
            if (whole < j.until) {
                k.candles = std::min(k.candles, whole);  // the last one is read again
                const auto it = announced.find(symbol);
                k.hours.funding[static_cast<size_t>(whole - first)] = it == announced.end() ? 0.f : static_cast<float>(it->second);
            }
            // Without these the engine can still decide.
            if (j.ok && j.lately && !readCrowd(rest, symbol, k, first, j.until, j.changed, stopped, err)) ++noCrowd;
            if (bybit::refused(err)) refused = true;
            const size_t n = ++done;
            if (progress) {
                std::lock_guard lock(pmu);
                progress(static_cast<int>(n), static_cast<int>(jobs.size()));
            }
        }
    };
    std::vector<std::thread> pool;
    for (size_t t = 0; t < std::min<size_t>(kThreads, jobs.size()); ++t) pool.emplace_back(work);
    for (auto& t : pool) t.join();

    long changed = end;
    for (const Job& j : jobs) changed = std::min(changed, j.changed);
    if (changed < end && !cache.save(cachePath(), todayPath(), rest.baseUrl(), changed)) logWarn("could not save " + cachePath());
    if (cancel && cancel->load()) {
        d.error = "cancelled";
        return d;
    }
    if (refused) {
        d.error = "Bybit refuses this address for now (HTTP 403)";
        return d;
    }
    for (size_t k = 0; k < coins.size(); ++k)
        if (!jobs[k].ok) d.failed.insert(coins[k].base);
    if (d.failed.size() * 10 > coins.size()) {
        d.error = "the hourly candles of " + std::to_string(d.failed.size()) + " of " + std::to_string(coins.size()) + " markets could not be downloaded";
        return d;
    }
    d.noCrowd = noCrowd;
    auto m = std::make_shared<Market>();
    m->at = at;
    m->early = early;
    for (size_t k = 0; k < coins.size(); ++k) {
        Coin c = std::move(jobs[k].known->hours);
        c.base = coins[k].base;
        c.member = std::move(coins[k].member);
        c.adv = std::move(coins[k].adv);
        c.listed = coins[k].listed;
        m->coins.push_back(std::move(c));
    }
    d.market = std::move(m);
    return d;
}

}  // namespace cw::learned
