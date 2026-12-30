#include "auto/flow_trader.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

#include "auto/hours.hpp"
#include "auto/learned.hpp"
#include "bybit/rest.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw::flow {

namespace {

constexpr double kDay = 86400, kHour = 3600, kBar = 14400;
constexpr char kMagic[] = "CWFLOW1";

std::string cachePath() { return dataDir() + "/flow_cache.bin"; }
// What the engine learned from the real market stays there while someone looks at the testnet, which has prices of its own.
std::string forecastsPath(const std::string& host) { return dataDir() + (host.find("testnet") == std::string::npos ? "/forecasts.bin" : "/forecasts_testnet.bin"); }

// The learned engine decides for each full hour a few minutes before it: as tested its orders go out two minutes before the hour, sooner
// than those of everyone who waits for its candle (strategy/PROTOCOL23.md). The download and the forecasts take one to two minutes.
BookStrategy::Times hourly() {
    const char* t = std::getenv("CANDLEWICK_EARLY_SECONDS");  // for the tests
    return {kHour, t && *t ? -std::atof(t) : -240.0};
}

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

// Brings one market up to yesterday's close. False when Bybit did not answer.
bool update(const bybit::Rest& rest, const std::string& symbol, Days& d, const Params& prm, long today, double now,
            const bybit::Stopped& stopped, std::string& err) {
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
            if (!bybit::ask(stopped, err, [&] { bars = rest.klines(Category::Linear, symbol, "240", end, want, &err); })) return false;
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
    if (!bybit::ask(stopped, err, funding)) return false;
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
    const double at = hourly().slot(now);  // the full hour the learned engine decides for
    bool early = false;                    // it is still to come
    if (learned)
        if (const std::string wait = learned::notReady(rest, at, early); !wait.empty()) {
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
    // How far it is, in thousandths: the days, the hours and the forecasts.
    const auto tell = [&](double done, int from, int to) {
        if (progress) progress(from + static_cast<int>(done * (to - from)), 1000);
    };
    const bybit::Stopped stopped = [&] { return refused.load() || (cancel && cancel->load()); };
    auto work = [&] {
        for (size_t k; (k = next++) < todo.size();) {
            if (stopped()) return;
            std::string why;
            ok[k] = update(rest, d.symbols.at(todo[k].first), todo[k].second, prm, today, now, stopped, why);
            if (!ok[k] && bybit::refused(why)) refused = true;
            const size_t n = ++done;
            std::lock_guard lock(pmu);
            tell(static_cast<double>(n) / static_cast<double>(todo.size()), 0, learned ? 150 : 1000);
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
        std::map<std::string, Instrument> byBase;
        for (const auto& [base, symbol] : d.symbols) byBase[base] = d.instruments.at(symbol);
        auto coins = learned::coinsFor(panel, at);
        for (auto& c : coins) c.listed = byBase.at(c.base).launch;
        auto h = learned::download(rest, std::move(coins), byBase, at, early, cancel, [&](int n, int of) { tell(static_cast<double>(n) / of, 150, 750); });
        if (!h.error.empty()) {
            d.error = h.error;
            return d;
        }
        for (const auto& base : h.failed)
            if (d.stale.insert(d.symbols.at(base)).second) ++d.failed;
        d.hours = h.market;
        // The forecasts of the last 60 days are kept: only those of new hours are made.
        static std::string where;
        static std::unique_ptr<learned::Memory> memory;
        if (const std::string path = forecastsPath(rest.baseUrl()); !memory || where != path) memory = std::make_unique<learned::Memory>(where = path);
        d.forecasts = learned::forecasts(*d.hours, learned::Engines::builtin(), *memory, rest.baseUrl(), h.whole(), cancel, [&](double x) { tell(x, 750, 1000); });
        if (cancel && cancel->load()) {
            d.error = "cancelled";
            return d;
        }
        if (!d.forecasts) {
            d.error = "the hourly candles of BTC or ETH are missing, or the learned engine's numbers are damaged";
            return d;
        }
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
    out.universe = static_cast<int>(p.coins.size());
    // The daily book at its normal risk, whatever is chosen: the optimiser puts it in its own units.
    Params normal;
    normal.minTurnover = prm.minTurnover;
    const Book book = p.rows() < static_cast<size_t>(kMinDays) ? Book{} : targetWeights(p, normal);
    const auto btc = std::find_if(m.coins.begin(), m.coins.end(), [](const learned::Coin& c) { return c.base == "BTC"; });
    if (book.weights.empty() || btc == m.coins.end()) {
        out.error = "not enough history (" + std::to_string(p.rows()) + " days)";
        return out;
    }
    if (std::isnan(btc->close.back())) {
        out.error = "the last hour's candles are not there yet";
        return out;
    }
    // As it was held on each of the last days: decided at 00:00 on the days before. A few minutes before 00:00 the coming day's book is not
    // known yet: until 01:00 the one before stands.
    std::vector<std::vector<double>> held(learned::kBack + 1, std::vector<double>(m.coins.size(), 0.0));
    const long lastDay = static_cast<long>(std::floor(p.days.back() / kDay + 0.5)), days = static_cast<long>(book.path.size());
    for (size_t j = 0; j < m.coins.size(); ++j) {
        const auto it = std::find(p.coins.begin(), p.coins.end(), m.coins[j].base);
        if (it == p.coins.end()) continue;
        const auto col = static_cast<size_t>(it - p.coins.begin());
        for (int u = 0; u <= learned::kBack; ++u) {
            const long row = std::min(days - 1, days - 1 - (lastDay - (m.day() - learned::kBack + u - 1)));
            if (row >= 0 && row < days) held[static_cast<size_t>(u)][j] = book.path[static_cast<size_t>(row)][col];
        }
    }
    const learned::Decision x = learned::decide(m, *d.forecasts, held, learned::limitsFor(prm.targetVol));
    if (x.weights.empty()) {
        out.error = "the learned engine's data does not fit";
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
    out.scale = x.risk;
    const learned::Crowd& crowd = d.forecasts->crowd;
    out.note = std::string(crowd.used ? "open interest used" : "open interest left out, Bybit's does not look like what the engine learned from") + " (known for " +
               fmt(crowd.known * 100, 0) + "%, alike " + fmt(crowd.alike, 2) + ", " + std::to_string(crowd.odd) + " odd)" + (d.forecasts->steps ? ", " + std::to_string(d.forecasts->steps) + " lessons learned" : "");
    out.asofTime = m.at;
    out.asof = fmtTime(m.at, false, false) + " UTC";
    if (out.weights.empty()) out.error = "no positions came out of the data";
    return out;
}

Params paramsFrom(const EchoSettings& s) {
    Params p;
    // The level above Max is the learned engine's: it was never tried with the daily book alone.
    const double vol = std::min(s.targetVol, s.learned ? learned::kMostVol : learned::kMaxVol);
    // Above its normal risk the caps grow with it, up to Max (strategy/risk_levels.py). With fixed caps more risk
    // only bends the book out of shape: a deeper fall for hardly more profit.
    const double grow = std::max(1.0, std::min(vol, learned::kMaxVol) / p.targetVol);
    p.targetVol = vol;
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
        return (s.learned ? std::string("a daily long/short book and a learned engine (") : std::string("a daily long/short book (")) +
               fmt(s.targetVol * 100, 0) + "% target volatility";
    };
    b.times = [](const EchoSettings& s) { return s.learned ? hourly() : BookStrategy::Times{kDay, s.rebalanceMinute * 60.0}; };
    // Limit orders one tick better than the last price, moved every minute; after 15 minutes the rest goes at market.
    b.limits = {900, 60, 5};
    if (const char* t = std::getenv("CANDLEWICK_LIMIT_SECONDS"); t && *t) {  // for the tests; 0: at market at once
        b.limits.lasts = std::atof(t);
        b.limits.moves = b.limits.lasts / 15;
        b.limits.looks = std::min(b.limits.looks, b.limits.lasts / 30);
    }
    b.skipped = [](const EchoSettings&) { return std::string("another position is open there"); };
    // It holds up to 5 times its money, above its normal risk up to 10 times: that takes half of the money as margin.
    b.leverage = [](const EchoSettings& s) { return s.targetVol > 0.401 ? 20 : 10; };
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
        if (s.learned && !(d.hours && d.forecasts)) {
            t.error = "the hourly candles are not there yet";
            return t;
        }
        t = s.learned ? mixTargets(d, paramsFrom(s), skip) : computeTargets(*p, d.symbols, paramsFrom(s), skip);
        fitSmallOrders(t, money, d.prices, d.instruments, paramsFrom(s), s.learned);
        return t;
    };
    b.more = [](std::vector<echo::PlannedOrder>& orders, const EchoSettings& s, const BookStrategy::Numbers& weights, double money, const BookStrategy::Numbers& positions,
                const BookStrategy::Numbers& prices, const std::map<std::string, Instrument>& instruments) {
        if (s.learned && s.targetVol > learned::kMaxVol - 1e-6 && money <= kFillUpTo) fillSides(orders, weights, money, positions, prices, instruments);
    };
    return b;
}

}  // namespace cw::flow
