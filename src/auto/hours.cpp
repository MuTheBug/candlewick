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

constexpr char kMagic[] = "CWHOURS2";
constexpr long kDayHours = 24;
constexpr long kFundingHours = 2900;  // the engine looks no further back in the funding, and in the premium index
constexpr int kPremiumBars = 560;
constexpr int kThreads = 12;  // most of the time is spent waiting for answers

std::string cachePath() { return dataDir() + "/hours_cache.bin"; }

long hourOf(double t) { return static_cast<long>(std::floor(t / 3600 + 1e-6)); }

// The columns of a coin and their lengths.
template <class C>
auto columns(C& c) {
    return std::array{&c.close, &c.high, &c.low, &c.turnover, &c.funding, &c.interest, &c.accounts, &c.premium};
}
constexpr size_t kPremium = 7;  // the last one goes by 4-hour bars
size_t lengthOf(size_t column) { return static_cast<size_t>(column < kPremium ? kHours : kHours / kBar); }

bool whole(const Coin& c) {
    const auto x = columns(c);
    for (size_t i = 0; i < x.size(); ++i)
        if (x[i]->size() != lengthOf(i)) return false;
    return true;
}

// Reads what is missing of the window that ends at `end`. False when Bybit did not answer.
bool refresh(const bybit::Rest& rest, const std::string& symbol, Coin& c, long end, const std::atomic<bool>* cancel, std::string& err) {
    const long first = end - kHours;
    // The last two known hours again, should they have been read before they were final.
    const long from = std::max(first, c.known - 2);
    for (long last = end; last > from;) {
        const int want = static_cast<int>(std::min(last - from, 1000L));
        std::vector<Candle> bars;
        if (!bybit::ask(cancel, err, [&] { bars = rest.klines(Category::Linear, symbol, "60", static_cast<int64_t>(last) * 3600000 - 1, want, &err); })) return false;
        for (const Candle& b : bars) {
            const long k = hourOf(b.t) - first;
            if (k < 0 || k >= kHours || !(b.c > 0) || !(b.turnover > 0)) continue;  // no trade in it: no price
            const auto i = static_cast<size_t>(k);
            c.close[i] = static_cast<float>(b.c);
            c.high[i] = static_cast<float>(b.h);
            c.low[i] = static_cast<float>(b.l);
            c.turnover[i] = static_cast<float>(b.turnover);
        }
        if (static_cast<int>(bars.size()) < want) break;  // it was listed here
        last = std::min(last - 1, hourOf(bars.front().t));
    }
    // Funding paid at 08:00 belongs to the hour that ends there, as in the data the model learned from.
    const long paidFrom = std::max(from, end - kFundingHours);
    std::vector<std::pair<double, double>> rates;
    if (!bybit::ask(cancel, err, [&] { rates = rest.fundingHistory(symbol, static_cast<int64_t>(paidFrom) * 3600000 + 1, static_cast<int64_t>(end) * 3600000 + 59999, &err); }))
        return false;
    std::fill(c.funding.begin() + (paidFrom - first), c.funding.end(), 0.f);
    for (const auto& [t, rate] : rates) {
        const long k = hourOf(t) - 1 - first;
        if (k >= paidFrom - first && k < kHours) c.funding[static_cast<size_t>(k)] += static_cast<float>(rate);
    }
    const int bars = static_cast<int>(std::min<long>((end - from + kBar - 1) / kBar, kPremiumBars));
    std::vector<std::pair<double, double>> premium;
    if (!bybit::ask(cancel, err, [&] { premium = rest.premiumIndex(symbol, "240", static_cast<int64_t>(end) * 3600000 - 1, bars, &err); }) &&
        err.rfind("retCode 10001", 0) != 0)  // that one means it has none
        return false;
    for (const auto& [t, x] : premium) {
        const long k = (hourOf(t) - first) / kBar;
        if (hourOf(t) >= first && k < kHours / kBar) c.premium[static_cast<size_t>(k)] = static_cast<float>(x);
    }
    c.known = end;
    return true;
}

// One of the coins the second engine looks at in the 90 days worked out again.
bool compared(const Coin& c) {
    constexpr size_t kDays = static_cast<size_t>(kReplay) * kBar / 24 + 2;
    return std::any_of(c.wide.size() > kDays ? c.wide.end() - kDays : c.wide.begin(), c.wide.end(), [](char x) { return x != 0; });
}

// The same for its open interest and the accounts that are long. An hour's number is the one stamped as it ended; the
// engine reads them an hour late, so the last one is not asked for.
bool refreshCrowd(const bybit::Rest& rest, const std::string& symbol, Coin& c, long end, const std::atomic<bool>* cancel, std::string& err) {
    const long first = end - kHours, from = std::max({end - kCrowdHours, c.crowdKnown - 2, hourOf(c.listed)}), last = end - 1;
    if (from >= last) return true;
    const int64_t startMs = static_cast<int64_t>(from + 1) * 3600000, endMs = static_cast<int64_t>(last) * 3600000;
    for (auto* column : {&c.interest, &c.accounts}) {
        std::vector<std::pair<double, double>> x;
        const auto request = [&] { x = column == &c.interest ? rest.openInterest(symbol, startMs, endMs, &err) : rest.accountRatio(symbol, startMs, endMs, &err); };
        if (!bybit::ask(cancel, err, request) && err.rfind("retCode 10001", 0) != 0) return false;  // that one means it has none
        for (const auto& [t, v] : x) {
            const long k = static_cast<long>(std::floor(t / 3600 + 0.5)) - 1 - first;
            if (k >= 0 && k < kHours && v > 0) (*column)[static_cast<size_t>(k)] = static_cast<float>(v);
        }
    }
    c.crowdKnown = last;
    return true;
}

}  // namespace

std::vector<Coin> coinsFor(const flow::Panel& p, double at, const flow::Params& prm) {
    std::vector<Coin> out;
    if (p.rows() == 0) return out;
    const size_t N = p.coins.size(), T = p.rows();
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
    const long end = hourOf(at), firstDay = (end - kHours) / kDayHours, lastDay = (end - 1) / kDayHours;
    const long bookFrom = (end - static_cast<long>(kReplay) * kBar) / kDayHours;
    const long day0 = static_cast<long>(std::floor(p.days.front() / 86400 + 1e-6));
    const auto D = static_cast<size_t>(lastDay - firstDay + 1);
    std::vector<std::vector<char>> member(N, std::vector<char>(D, 0)), wide = member;
    std::vector<char> wanted(N, 0);
    std::vector<size_t> in;
    for (size_t d = 0; d <= D; ++d) {  // one more than the window has: the daily book of a decision at 00:00 is from that day
        const long row = firstDay + static_cast<long>(d) - 1 - day0;  // what was known when the day began
        if (row < 0 || row >= static_cast<long>(T)) continue;
        const auto t = static_cast<size_t>(row);
        in.clear();
        for (size_t j = 0; j < N; ++j)
            if (age[j][t] >= kMinAge && adv[j][t] >= std::min(kWideTurnover, prm.minTurnover)) in.push_back(j);
        std::stable_sort(in.begin(), in.end(), [&](size_t a, size_t b) { return adv[a][t] > adv[b][t]; });
        const auto top = static_cast<size_t>(std::partition_point(in.begin(), in.end(), [&](size_t j) { return adv[j][t] >= prm.minTurnover; }) - in.begin());
        if (d < D)
            for (size_t k = 0; k < in.size() && k < static_cast<size_t>(kWide); ++k) {
                if (k < top && k < static_cast<size_t>(kTop)) member[in[k]][d] = wanted[in[k]] = 1;
                if (adv[in[k]][t] >= kWideTurnover) wide[in[k]][d] = wanted[in[k]] = 1;
            }
        // The daily book ranks at most 100 coins that are at least 30 to 120 days old.
        int older = 0;
        for (size_t k = 0; k < top && older < 100 && firstDay + static_cast<long>(d) >= bookFrom; ++k) {
            wanted[in[k]] = 1;
            older += age[in[k]][t] >= 120 && !std::isnan(p.close[in[k]][t]);
        }
    }
    for (size_t j = 0; j < N; ++j) {
        if (!wanted[j]) continue;
        Coin c;
        c.base = p.coins[j];
        c.member = member[j];
        c.wide = wide[j];
        for (size_t d = 0; d < D; ++d) {
            const long row = firstDay + static_cast<long>(d) - 1 - day0;
            c.adv.push_back(row >= 0 && row < static_cast<long>(T) ? adv[j][static_cast<size_t>(row)] : 0.0);
        }
        out.push_back(std::move(c));
    }
    return out;
}

std::string notClosedYet(const bybit::Rest& rest, double at) {
    std::string err;
    const auto bars = rest.klines(Category::Linear, "BTCUSDT", "60", 0, 2, &err);
    if (!err.empty()) return "Bybit did not answer: " + err;
    if (bars.empty() || bars.back().t < at - 1) return "the last hour has not closed on Bybit yet (is this device's clock right?)";
    // Funding is paid at 00:00, 08:00 and 16:00 (by some coins more often) and published a little later.
    if (hourOf(at) % 8 == 0 && nowSeconds() < at + 600) {
        const auto ms = static_cast<int64_t>(at) * 1000;
        const auto paid = rest.fundingHistory("BTCUSDT", ms - 3600000, ms + 59999, &err);
        if (err.empty() && (paid.empty() || paid.back().first < at - 1)) return "the funding just paid is not published yet";
    }
    return "";
}

void slideHours(Coin& c, long by) {
    const auto x = columns(c);
    for (size_t i = 0; i < x.size(); ++i) {
        const size_t n = lengthOf(i), k = static_cast<size_t>(i < kPremium ? by : by / kBar);
        if (x[i]->size() != n || by < 0 || k >= n) {
            x[i]->assign(n, static_cast<float>(kNaN));
            c.known = c.crowdKnown = 0;
        } else if (k > 0) {
            x[i]->erase(x[i]->begin(), x[i]->begin() + static_cast<long>(k));
            x[i]->resize(n, static_cast<float>(kNaN));
        }
    }
}

bool saveHours(const std::string& path, const std::string& host, long end, const std::map<std::string, const Coin*>& coins) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        auto put = [&](const auto& v) { f.write(reinterpret_cast<const char*>(&v), sizeof v); };
        auto text = [&](const std::string& s) {
            put(static_cast<uint32_t>(s.size()));
            f.write(s.data(), static_cast<std::streamsize>(s.size()));
        };
        f.write(kMagic, sizeof kMagic);
        text(host);
        put(static_cast<int64_t>(end));
        put(static_cast<uint32_t>(coins.size()));
        for (const auto& [symbol, c] : coins) {
            if (!whole(*c)) return false;
            text(symbol);
            put(static_cast<int64_t>(c->known));
            put(static_cast<int64_t>(c->crowdKnown));
            for (const auto* x : columns(*c)) f.write(reinterpret_cast<const char*>(x->data()), static_cast<std::streamsize>(x->size() * sizeof(float)));
        }
        put(static_cast<uint32_t>(0x40045));  // written whole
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

std::map<std::string, Coin> loadHours(const std::string& path, const std::string& host, long* end) {
    std::map<std::string, Coin> out;
    std::ifstream f(path, std::ios::binary);
    if (!f) return out;
    auto get = [&](auto v) {
        f.read(reinterpret_cast<char*>(&v), sizeof v);
        return f ? v : decltype(v){};
    };
    auto text = [&] {
        const uint32_t n = get(uint32_t{});
        std::string s(n <= 1000 ? n : 0, '\0');
        f.read(s.data(), static_cast<std::streamsize>(s.size()));
        return s;
    };
    char magic[sizeof kMagic] = {};
    f.read(magic, sizeof magic);
    if (!std::equal(magic, magic + sizeof magic, kMagic) || text() != host) return out;
    *end = static_cast<long>(get(int64_t{}));
    const uint32_t n = get(uint32_t{});
    for (uint32_t i = 0; i < n && f; ++i) {
        const std::string symbol = text();
        Coin c;
        c.known = static_cast<long>(get(int64_t{}));
        c.crowdKnown = static_cast<long>(get(int64_t{}));
        const auto x = columns(c);
        for (size_t k = 0; k < x.size(); ++k) {
            x[k]->resize(lengthOf(k));
            f.read(reinterpret_cast<char*>(x[k]->data()), static_cast<std::streamsize>(x[k]->size() * sizeof(float)));
        }
        if (f) out[symbol] = std::move(c);
    }
    if (get(uint32_t{}) != 0x40045 || !f || *end % kBar != 0) out.clear();
    return out;
}

Hours download(const bybit::Rest& rest, std::vector<Coin> coins, const std::map<std::string, std::string>& symbols, double at,
               const std::atomic<bool>* cancel, const std::function<void(int, int)>& progress) {
    Hours d;
    const long end = hourOf(at);
    long was = 0;
    {
        auto cache = loadHours(cachePath(), rest.baseUrl(), &was);
        for (Coin& c : coins) {
            auto it = cache.find(symbols.at(c.base));
            if (it != cache.end()) {
                for (size_t k = 0; k < columns(c).size(); ++k) *columns(c)[k] = std::move(*columns(it->second)[k]);
                c.known = it->second.known;
                c.crowdKnown = it->second.crowdKnown;
            }
            slideHours(c, it == cache.end() ? -1 : end - was);
        }
    }
    std::vector<char> ok(coins.size(), 0);
    std::atomic<int> noCrowd{0};
    std::atomic<size_t> next{0}, done{0};
    std::atomic<bool> read{false}, refused{false};
    std::mutex pmu;
    auto work = [&] {
        for (size_t k; (k = next++) < coins.size();) {
            if (refused || (cancel && cancel->load())) return;
            Coin& c = coins[k];
            const std::string& symbol = symbols.at(c.base);
            std::string err;
            ok[k] = c.known == end;
            if (!ok[k]) {
                read = true;
                ok[k] = refresh(rest, symbol, c, end, cancel, err);
            }
            // Without these the engine can still decide.
            if (ok[k] && !refused && compared(c) && c.crowdKnown < end - 1) {
                read = true;
                if (!refreshCrowd(rest, symbol, c, end, cancel, err)) ++noCrowd;
            }
            if (bybit::refused(err)) refused = true;
            const size_t n = ++done;
            if (progress) {
                std::lock_guard lock(pmu);
                progress(static_cast<int>(n), static_cast<int>(coins.size()));
            }
        }
    };
    std::vector<std::thread> pool;
    for (size_t t = 0; t < std::min<size_t>(kThreads, coins.size()); ++t) pool.emplace_back(work);
    for (auto& t : pool) t.join();

    if (read) {
        std::map<std::string, const Coin*> all;
        for (const Coin& c : coins) all[symbols.at(c.base)] = &c;
        if (!saveHours(cachePath(), rest.baseUrl(), end, all)) logWarn("could not save " + cachePath());
    }
    if (cancel && cancel->load()) {
        d.error = "cancelled";
        return d;
    }
    if (refused) {
        d.error = "Bybit refuses this address for now (HTTP 403)";
        return d;
    }
    for (size_t k = 0; k < coins.size(); ++k)
        if (!ok[k]) d.failed.insert(coins[k].base);
    if (d.failed.size() * 10 > coins.size()) {
        d.error = "the hourly candles of " + std::to_string(d.failed.size()) + " of " + std::to_string(coins.size()) + " markets could not be downloaded";
        return d;
    }
    d.noCrowd = noCrowd;
    auto m = std::make_shared<Market>();
    m->at = at;
    m->coins = std::move(coins);
    d.market = std::move(m);
    return d;
}

}  // namespace cw::learned
