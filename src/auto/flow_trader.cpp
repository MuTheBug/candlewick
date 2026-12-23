#include "auto/flow_trader.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

#include "auto/hours.hpp"
#include "auto/learned.hpp"
#include "bybit/rest.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw::flow {

namespace {

constexpr double kDay = 86400, kBar = 14400;
constexpr char kMagic[] = "CWFLOW1";

std::string cachePath() { return dataDir() + "/flow_cache.bin"; }

void put(std::string& out, const void* p, size_t n) { out.append(static_cast<const char*>(p), n); }
template <class T>
void put(std::string& out, T v) {
    put(out, &v, sizeof v);
}
void put(std::string& out, const std::string& s) {
    put(out, static_cast<uint32_t>(s.size()));
    out += s;
}

struct Reader {
    const std::string& s;
    size_t at = 0;
    bool ok = true;
    template <class T>
    T get() {
        T v{};
        if (!ok || s.size() - at < sizeof v) {
            ok = false;
            return v;
        }
        std::memcpy(&v, s.data() + at, sizeof v);
        at += sizeof v;
        return v;
    }
    std::string text() {
        const uint32_t n = get<uint32_t>();
        if (!ok || s.size() - at < n) {
            ok = false;
            return {};
        }
        at += n;
        return s.substr(at - n, n);
    }
};

bool pause(const std::atomic<bool>* cancel, int ms) {
    for (int t = 0; t < ms; t += 50) {
        if (cancel && cancel->load()) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return true;
}

// Brings one market up to yesterday's close. False when Bybit did not answer.
bool update(const bybit::Rest& rest, const std::string& symbol, Days& d, const Params& prm, long today, double now,
            const std::atomic<bool>* cancel, std::string& err) {
    const long oldest = today - kDays;
    d.rows.erase(d.rows.begin(), d.rows.lower_bound(oldest));
    d.rows.erase(d.rows.lower_bound(today), d.rows.end());
    // From the day after the last complete one (a day without its 20:00 candle is read again).
    while (!d.rows.empty() && std::isnan(d.rows.rbegin()->second[5])) d.rows.erase(std::prev(d.rows.end()));
    const long from = d.rows.empty() ? oldest : d.rows.rbegin()->first + 1;
    if (from < today) {
        std::vector<Candle> all;
        const double start = static_cast<double>(from) * kDay;
        int64_t end = 0;
        for (int page = 0; page < 4; ++page) {
            const double newest = end > 0 ? static_cast<double>(end) / 1000.0 : now;
            const int want = std::clamp(static_cast<int>((newest - start) / kBar) + 2, 2, 1000);
            std::vector<Candle> bars;
            if (!bybit::ask(cancel, err, [&] { bars = rest.klines(Category::Linear, symbol, "240", end, want, &err); })) return false;
            if (bars.empty()) break;
            const double first = bars.front().t;
            const bool full = static_cast<int>(bars.size()) >= want;
            all.insert(all.begin(), bars.begin(), bars.end());
            if (first <= start || !full) break;
            end = static_cast<int64_t>(first) * 1000 - 1;
        }
        all.erase(std::remove_if(all.begin(), all.end(), [&](const Candle& c) { return c.t < start; }), all.end());
        addCandles(d, all, today);
    }
    if (d.rows.empty() || !everLiquid(d, prm.minTurnover, today)) return true;
    d.fund.erase(d.fund.begin(), d.fund.lower_bound(oldest));
    d.fund.erase(d.fund.lower_bound(today), d.fund.end());
    const long since = d.fundFrom >= 0 && d.fundFrom <= std::max(oldest, d.rows.begin()->first) && d.fundTo >= oldest ? d.fundTo + 1 : oldest;
    if (since >= today) return true;
    std::vector<std::pair<double, double>> got;
    const auto funding = [&] {
        got = rest.fundingHistory(symbol, static_cast<int64_t>(since) * 86400000, static_cast<int64_t>(today) * 86400000 - 1, &err);
    };
    if (!bybit::ask(cancel, err, funding)) return false;
    d.fund.erase(d.fund.lower_bound(since), d.fund.end());
    for (const auto& [t, r] : got) d.fund[static_cast<long>(std::floor(t / kDay))] += r;
    if (since == oldest) d.fundFrom = oldest;
    d.fundTo = today - 1;
    return true;
}

}  // namespace

std::string packCache(const std::string& host, const std::map<std::string, Days>& coins) {
    std::string out(kMagic, sizeof kMagic);
    put(out, host);
    put(out, static_cast<uint32_t>(coins.size()));
    for (const auto& [symbol, d] : coins) {
        put(out, symbol);
        put(out, static_cast<int64_t>(d.fundFrom));
        put(out, static_cast<int64_t>(d.fundTo));
        put(out, static_cast<uint32_t>(d.rows.size()));
        for (const auto& [day, r] : d.rows) {
            put(out, static_cast<int64_t>(day));
            put(out, r.data(), 7 * sizeof(double));
        }
        put(out, static_cast<uint32_t>(d.fund.size()));
        for (const auto& [day, x] : d.fund) {
            put(out, static_cast<int64_t>(day));
            put(out, x);
        }
    }
    put(out, static_cast<uint32_t>(0xF10F10));  // written whole
    return out;
}

std::map<std::string, Days> unpackCache(const std::string& host, const std::string& bytes) {
    std::map<std::string, Days> coins;
    if (bytes.compare(0, sizeof kMagic, std::string(kMagic, sizeof kMagic)) != 0) return coins;
    Reader in{bytes, sizeof kMagic};
    if (in.text() != host) return coins;
    const uint32_t n = in.get<uint32_t>();
    for (uint32_t i = 0; i < n && in.ok; ++i) {
        const std::string symbol = in.text();
        Days d;
        d.fundFrom = static_cast<long>(in.get<int64_t>());
        d.fundTo = static_cast<long>(in.get<int64_t>());
        for (uint32_t k = in.get<uint32_t>(); k-- > 0 && in.ok;) {
            auto& r = d.rows[static_cast<long>(in.get<int64_t>())];
            r.resize(7);
            for (double& x : r) x = in.get<double>();
        }
        for (uint32_t k = in.get<uint32_t>(); k-- > 0 && in.ok;) {
            const long day = static_cast<long>(in.get<int64_t>());
            d.fund[day] = in.get<double>();
        }
        coins[symbol] = std::move(d);
    }
    if (in.get<uint32_t>() != 0xF10F10 || !in.ok || in.at != bytes.size()) coins.clear();
    return coins;
}

EchoMarketData download(const bybit::Rest& rest, const Params& prm, bool learned, const std::atomic<bool>* cancel,
                        const std::function<void(int, int)>& progress) {
    EchoMarketData d;
    static std::timed_mutex one;
    std::unique_lock turn(one, std::defer_lock);
    while (!turn.try_lock_for(std::chrono::milliseconds(200)))
        if (cancel && cancel->load()) {
            d.error = "cancelled";
            return d;
        }
    std::string err;
    const auto list = rest.instruments(Category::Linear, &err);
    if (list.empty() || !err.empty()) {
        d.error = "could not load the markets" + (err.empty() ? std::string() : ": " + err);
        return d;
    }
    for (const auto& ins : list)
        if (inUniverse(ins) && !d.symbols.count(ins.base)) {
            d.symbols[ins.base] = ins.symbol;
            d.instruments[ins.symbol] = ins;
        }
    const double now = nowSeconds();
    const long today = static_cast<long>(std::floor(now / kDay));
    const double at = std::floor(now / kBar) * kBar;  // the learned engine decides on the last 4-hour candles
    if (learned)
        if (const std::string wait = learned::notClosedYet(rest, at); !wait.empty()) {
            d.error = wait;
            return d;
        }
    std::map<std::string, Days> cache;
    if (auto bytes = readFile(cachePath())) cache = unpackCache(rest.baseUrl(), *bytes);
    std::vector<std::pair<std::string, Days>> todo;  // base, what is known
    for (const auto& [base, symbol] : d.symbols) todo.push_back({base, cache.count(symbol) ? std::move(cache[symbol]) : Days{}});
    cache.clear();
    std::vector<char> ok(todo.size(), 0);
    std::atomic<size_t> next{0}, done{0};
    std::atomic<bool> refused{false};
    std::mutex pmu;
    auto work = [&] {
        for (size_t k; (k = next++) < todo.size();) {
            if (refused || (cancel && cancel->load())) return;
            std::string why;
            ok[k] = update(rest, d.symbols.at(todo[k].first), todo[k].second, prm, today, now, cancel, why);
            if (!ok[k] && bybit::refused(why)) refused = true;
            const size_t n = ++done;
            if (progress) {
                std::lock_guard lock(pmu);
                progress(static_cast<int>(n), static_cast<int>(todo.size() * (learned ? 2 : 1)));
            }
        }
    };
    std::vector<std::thread> pool;
    for (size_t t = 0; t < std::min<size_t>(4, todo.size()); ++t) pool.emplace_back(work);
    for (auto& t : pool) t.join();

    std::map<std::string, Days> bySymbol, good;
    for (size_t k = 0; k < todo.size(); ++k) {
        const std::string& symbol = d.symbols.at(todo[k].first);
        if (ok[k]) {
            good[todo[k].first] = todo[k].second;
        } else {
            ++d.failed;
            d.stale.insert(symbol);
        }
        bySymbol[symbol] = std::move(todo[k].second);
    }
    if (!writeFile(cachePath(), packCache(rest.baseUrl(), bySymbol))) logWarn("could not save " + cachePath());
    if (cancel && cancel->load()) {
        d.error = "cancelled";
        return d;
    }
    if (refused) {
        d.error = "Bybit refuses this address for now (HTTP 403)";
        return d;
    }
    const Panel panel = makePanel(good, today);
    if (learned) {
        auto coins = learned::coinsFor(panel, at, prm);
        for (auto& c : coins) c.listed = d.instruments.at(d.symbols.at(c.base)).launch;
        auto h = learned::download(rest, std::move(coins), d.symbols, at, cancel, [&](int n, int of) {
            if (progress) progress(static_cast<int>(todo.size() + todo.size() * static_cast<size_t>(n) / static_cast<size_t>(of)), static_cast<int>(todo.size() * 2));
        });
        if (!h.error.empty()) {
            d.error = h.error;
            return d;
        }
        for (const auto& base : h.failed)
            if (d.stale.insert(d.symbols.at(base)).second) ++d.failed;
        d.hours = h.market;
    }
    for (const auto& t : rest.tickers(Category::Linear, &err))  // last: the prices it sizes and orders with
        if (t.last > 0) d.prices[t.symbol] = t.last;
    if (d.prices.empty()) {
        d.error = "could not load the prices" + (err.empty() ? std::string() : ": " + err);
        return d;
    }
    d.flow = std::make_shared<const Panel>(panel);
    return d;
}

echo::Targets mixTargets(const EchoMarketData& d, const Params& prm, const std::set<std::string>& skip) {
    echo::Targets out;
    const Panel& p = *d.flow;
    const learned::Market& m = *d.hours;
    const auto engines = learned::Engines::builtin();
    out.universe = static_cast<int>(p.coins.size());
    const Book book = p.rows() < static_cast<size_t>(kMinDays) ? Book{} : targetWeights(p, prm);
    const auto btc = std::find_if(m.coins.begin(), m.coins.end(), [](const learned::Coin& c) { return c.base == "BTC"; });
    if (book.weights.empty() || btc == m.coins.end() || !engines) {
        out.error = !engines ? "the learned engines' numbers are damaged" : "not enough history (" + std::to_string(p.rows()) + " days)";
        return out;
    }
    if (std::isnan(btc->close.back())) {
        out.error = "the last hour's candles are not there yet";
        return out;
    }
    // The daily book held at each of the last decisions: of that day, decided at its 00:00 on the days before.
    std::vector<std::vector<double>> held(learned::kReplay + 1, std::vector<double>(m.coins.size(), 0.0));
    const long lastDay = static_cast<long>(std::floor(p.days.back() / kDay + 0.5));
    for (size_t j = 0; j < m.coins.size(); ++j) {
        const auto it = std::find(p.coins.begin(), p.coins.end(), m.coins[j].base);
        if (it == p.coins.end()) continue;
        const auto col = static_cast<size_t>(it - p.coins.begin());
        for (int u = 0; u <= learned::kReplay; ++u) {
            const long day = static_cast<long>(std::floor((m.at - (learned::kReplay - u) * kBar) / kDay + 1e-9));
            const long row = static_cast<long>(book.path.size()) - 1 - (lastDay - (day - 1));
            if (row >= 0 && row < static_cast<long>(book.path.size())) held[static_cast<size_t>(u)][j] = book.path[static_cast<size_t>(row)][col];
        }
    }
    const learned::Decision x = learned::decide(m, held, engines, prm);
    if (x.weights.empty()) {
        out.error = "the learned engines' data does not fit";
        return out;
    }
    for (size_t j = 0; j < m.coins.size(); ++j) {
        const double w = x.weights[j];
        const auto it = d.symbols.find(m.coins[j].base);
        if (std::fabs(w) <= 1e-6 || it == d.symbols.end()) continue;
        if (skip.count(m.coins[j].base)) {
            out.skipped.push_back(m.coins[j].base);
            continue;
        }
        out.weights[it->second] = w;
        if (x.vol[j] > 0) out.vol[it->second] = x.vol[j];
        out.gross += std::fabs(w);
        out.net += w;
        out.longs += w > 0;
        out.shorts += w < 0;
    }
    out.eligible = x.forecasts;
    out.scale = x.scale;
    out.note = std::string(x.crowd.used ? "open interest used" : "open interest left out, Bybit's does not look like what the engine learned from") + " (known for " +
               fmt(x.crowd.known * 100, 0) + "%, alike " + fmt(x.crowd.alike, 2) + ", " + std::to_string(x.crowd.odd) + " odd)";
    out.asofTime = m.at;
    out.asof = fmtTime(m.at, false, false) + " UTC";
    if (out.weights.empty()) out.error = "no positions came out of the data";
    return out;
}

Params paramsFrom(const EchoSettings& s) {
    Params p;
    // Above its normal risk the caps grow with it (strategy/risk_levels.py). With fixed caps more risk
    // only bends the book out of shape: a deeper fall for hardly more profit.
    const double grow = std::max(1.0, s.targetVol / p.targetVol);
    p.targetVol = s.targetVol;
    p.maxGross = s.maxGross * grow;
    p.maxWeight *= grow;
    p.maxShort *= grow;
    p.minTurnover = s.minDollarVolM * 1e6;
    return p;
}

BookStrategy book() {
    BookStrategy b;
    b.name = "Strategy";
    b.file = "flow";
    b.role = TraderRole::Flow;
    b.data = "candles, funding and open interest";
    b.about = [](const EchoSettings& s) {
        return (s.learned ? std::string("a daily long/short book and two learned engines (") : std::string("a daily long/short book (")) +
               fmt(s.targetVol * 100, 0) + "% target volatility";
    };
    // The learned engines were tested two minutes after their decisions: a minute, and what the download takes.
    b.times = [](const EchoSettings& s) { return s.learned ? BookStrategy::Times{kBar, 60} : BookStrategy::Times{kDay, s.rebalanceMinute * 60.0}; };
    // Limit orders one tick better than the last price, moved every minute; after 15 minutes the rest goes at market.
    b.limits = {900, 60, 5};
    if (const char* t = std::getenv("CANDLEWICK_LIMIT_SECONDS"); t && *t) {  // for the tests; 0: at market at once
        b.limits.lasts = std::atof(t);
        b.limits.moves = b.limits.lasts / 15;
        b.limits.looks = std::min(b.limits.looks, b.limits.lasts / 30);
    }
    b.skipped = [](const EchoSettings&) { return std::string("another position is open there"); };
    b.download = [](const bybit::Rest& rest, const EchoSettings& s, const std::atomic<bool>* cancel, const BookStrategy::Progress& progress) {
        return download(rest, paramsFrom(s), s.learned, cancel, progress);
    };
    b.targets = [](const EchoMarketData& d, const EchoSettings& s, std::set<std::string> skip, double money) {
        echo::Targets t;
        const Panel* p = d.flow.get();
        const auto btc = p ? std::find(p->coins.begin(), p->coins.end(), "BTC") : std::vector<std::string>::const_iterator{};
        if (!p || btc == p->coins.end() || std::isnan(p->close[static_cast<size_t>(btc - p->coins.begin())].back())) {
            t.error = "yesterday's candles are not there yet";
            return t;
        }
        if (s.learned && !d.hours) {
            t.error = "the hourly candles are not there yet";
            return t;
        }
        t = s.learned ? mixTargets(d, paramsFrom(s), skip) : computeTargets(*p, d.symbols, paramsFrom(s), skip);
        fitSmallOrders(t, money, d.prices, d.instruments, paramsFrom(s));
        return t;
    };
    return b;
}

EchoSettings comparisonSettings(bool guard) {
    EchoSettings s = flowDefaults();
    s.budget = kCompareMoney;
    s.shortGuard = guard;
    return s;
}

BookStrategy comparisonBook(bool guard, std::shared_ptr<SharedDownload> shared) {
    BookStrategy b = book();
    b.name = guard ? "Comparison with the short guard" : "Comparison without the short guard";
    b.file = guard ? "compare_guard" : "compare_plain";
    b.comparison = true;
    b.download = [shared](const bybit::Rest& rest, const EchoSettings& s, const std::atomic<bool>* cancel, const BookStrategy::Progress& progress) {
        std::unique_lock lock(shared->mu, std::defer_lock);
        while (!lock.try_lock()) {
            if (!pause(cancel, 200)) {
                EchoMarketData d;
                d.error = "cancelled";
                return d;
            }
        }
        // Both rebalance at the same minute: the second takes what the first got, so they trade the same prices.
        if (monoSeconds() - shared->at < 300) return shared->data;
        EchoMarketData d = download(rest, paramsFrom(s), s.learned, cancel, progress);
        if (d.error.empty()) {
            shared->data = d;
            shared->at = monoSeconds();
        }
        return d;
    };
    return b;
}

}  // namespace cw::flow
