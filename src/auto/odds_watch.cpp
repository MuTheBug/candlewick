#include "auto/odds_watch.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "backtest/lab.hpp"
#include "bybit/rest.hpp"
#include "core/util.hpp"

namespace cw::oddswatch {

using json = nlohmann::json;

bool timeframeAllowed(int tfIndex) { return tfIndex >= kMinTf && tfIndex <= kMaxTf; }

int historyBars(int tfIndex) {
    const double sec = kTimeframes[static_cast<size_t>(std::clamp(tfIndex, 0, static_cast<int>(kTimeframes.size()) - 1))].seconds;
    return static_cast<int>(std::clamp(365.0 * 86400.0 / sec, 3000.0, 12000.0));
}

odds::Settings exits(double stopMoves, double pauseHours) {
    odds::Settings s;
    s.stopMoves = std::clamp(stopMoves, odds::kStopTight, odds::kStopWide);
    s.pauseHours = std::max(0.0, pauseHours);
    return s;
}

Reading read(const std::string& symbol, int tfIndex, const std::vector<Candle>& closed, const odds::Settings& os) {
    Reading r;
    r.symbol = symbol;
    r.tfIndex = tfIndex;
    r.bars = static_cast<int>(closed.size());
    if (closed.empty()) {
        r.error = "no bars";
        return r;
    }
    const double sec = kTimeframes[static_cast<size_t>(std::clamp(tfIndex, 0, static_cast<int>(kTimeframes.size()) - 1))].seconds;
    const odds::Output o = odds::compute(closed, sec, os);
    const size_t last = closed.size() - 1;
    r.barTime = closed[last].t;
    r.price = closed[last].c;
    if (std::isfinite(o.move[last])) r.movePct = o.move[last] * 100.0;
    if (std::isfinite(o.chanceLong[last])) r.chanceLong = o.chanceLong[last];
    if (std::isfinite(o.chanceShort[last])) r.chanceShort = o.chanceShort[last];
    r.verdict = o.verdict;
    r.reason = o.reason;
    r.record = o.record;
    r.chanceAllLong = o.chanceAllLong;
    r.chanceAllShort = o.chanceAllShort;
    r.longOn = o.longOn;
    r.shortOn = o.shortOn;
    r.restUntil = o.restUntil;
    // The open call, or else the last one the chart made.
    const odds::Call* k = nullptr;
    if (o.nowCall >= 0) k = &o.calls[static_cast<size_t>(o.nowCall)];
    for (size_t j = o.calls.size(); !k && j-- > 0;)
        if (o.calls[j].shown) k = &o.calls[j];
    if (k) {
        r.call.side = k->side;
        r.call.chance = k->chance;
        r.call.entry = k->entry;
        r.call.target = k->target;
        r.call.stop = k->stop;
        r.call.madeAt = closed[k->start].t;
        r.call.endedAt = k->open ? 0 : closed[k->end].t;
        r.call.result = k->result;
        r.call.open = k->open;
        r.call.pnlPct = k->pnlPct;
        r.newCall = k->start == last;
    }
    if (closed.size() <= o.warmBars) r.error = "too little history: it reads 30 days";
    return r;
}

Reading readGainers(const std::string& symbol, const std::vector<Candle>& closed, double minChance, double stopMoves) {
    Reading r;
    r.gainers = true;
    r.symbol = symbol;
    r.tfIndex = 5;
    r.bars = static_cast<int>(closed.size());
    r.shortOn = false;
    const gainers::Reading g = gainers::read(closed);
    r.barTime = g.barTime;
    r.price = g.price;
    r.error = g.error;
    if (!g.ok) {
        r.reason = g.error;
        return r;
    }
    r.movePct = g.movePct;
    r.chanceLong = g.up;
    r.chanceShort = g.down;
    r.turnover24h = g.turnover24h;
    r.reason = g.pattern;
    for (const auto& p : g.parts) r.parts.push_back(p.text);
    const bool setup = g.error.empty() && g.up >= minChance;
    r.verdict = setup ? "GAINER " + gainers::chanceText(g.up) : "no setup";
    r.longOn = true;
    if (setup) {
        r.newCall = true;
        r.call.side = 1;
        r.call.chance = g.up;
        r.call.entry = g.price;
        r.call.stop = gainers::stopFor(g.price, g.movePct, stopMoves);
        r.call.target = 0;  // no target: a trailing stop and 24 hours
        r.call.madeAt = g.barTime;
        r.call.open = true;
    }
    return r;
}

json toJson(const Reading& r) {
    auto r2 = [](double v) { return std::round(v * 100.0) / 100.0; };
    auto r3 = [](double v) { return std::round(v * 1000.0) / 1000.0; };
    if (r.gainers)
        return {{"kind", "gainers"},
                {"symbol", r.symbol},
                {"tf", "1h"},
                {"bars", r.bars},
                {"barTime", r.barTime},
                {"price", r.price},
                {"move", r2(r.movePct)},
                {"up", r.chanceLong < 0 ? -1.0 : r3(r.chanceLong)},
                {"down", r.chanceShort < 0 ? -1.0 : r3(r.chanceShort)},
                {"setup", r.newCall},
                {"verdict", r.verdict},
                {"pattern", r.reason},
                {"parts", r.parts},
                {"stop", r.call.stop},
                {"turnover", std::round(r.turnover24h)},
                {"error", r.error}};
    const odds::Record& rec = r.record;
    json call = nullptr;
    if (r.call.side != 0)
        call = {{"side", r.call.side},      {"chance", r3(r.call.chance)}, {"entry", r.call.entry},
                {"target", r.call.target},  {"stop", r.call.stop},         {"madeAt", r.call.madeAt},
                {"endedAt", r.call.endedAt}, {"result", r.call.result},    {"open", r.call.open},
                {"pct", r2(r.call.pnlPct)}};
    return {{"symbol", r.symbol},
            {"tf", kTimeframes[static_cast<size_t>(std::clamp(r.tfIndex, 0, static_cast<int>(kTimeframes.size()) - 1))].label},
            {"bars", r.bars},
            {"barTime", r.barTime},
            {"price", r.price},
            {"move", r2(r.movePct)},
            {"chanceLong", r.chanceLong < 0 ? -1.0 : r3(r.chanceLong)},
            {"chanceShort", r.chanceShort < 0 ? -1.0 : r3(r.chanceShort)},
            {"verdict", r.verdict},
            {"reason", r.reason},
            {"call", call},
            {"newCall", r.newCall},
            {"record", {{"calls", rec.calls}, {"kept", rec.kept}, {"broken", rec.broken}, {"ended", rec.ended},
                        {"avg", r2(rec.avgPct)}, {"sum", r2(rec.sumPct)}, {"t", r2(rec.t)}}},
            {"chanceAllLong", r.chanceAllLong < 0 ? -1.0 : r3(r.chanceAllLong)},
            {"chanceAllShort", r.chanceAllShort < 0 ? -1.0 : r3(r.chanceAllShort)},
            {"longOn", r.longOn},
            {"shortOn", r.shortOn},
            {"restUntil", r.restUntil},
            {"error", r.error}};
}

std::vector<std::string> parseList(const std::string& list) {
    std::vector<std::string> out;
    for (size_t p = 0, q; p < list.size(); p = q + 1) {
        q = list.find_first_of(", ;\n\t", p);
        if (q == std::string::npos) q = list.size();
        std::string sym = toUpper(trim(list.substr(p, q - p)));
        if (!sym.empty() && std::find(out.begin(), out.end(), sym) == out.end()) out.push_back(sym);
    }
    return out;
}

std::vector<std::string> pickSymbols(const std::vector<Ticker>& tickers, const std::vector<Instrument>& instruments,
                                     int count, const std::string& list, std::string* note) {
    std::map<std::string, const Instrument*> ins;
    for (const auto& i : instruments)
        if (i.status.empty() || i.status == "Trading") ins[i.symbol] = &i;
    std::vector<std::string> out;
    const auto wanted = parseList(list);
    if (!wanted.empty()) {
        std::vector<std::string> unknown;
        for (const auto& sym : wanted) {
            const bool usdt = sym.size() > 4 && sym.substr(sym.size() - 4) == "USDT";
            if (usdt && ins.count(sym)) out.push_back(sym);
            else unknown.push_back(sym);
        }
        if (note && !unknown.empty()) {
            std::string names;
            for (const auto& u : unknown) names += (names.empty() ? "" : ", ") + u;
            *note = "left out (not a USDT perpetual trading now): " + names;
        }
        return out;
    }
    std::vector<const Ticker*> eligible;
    for (const auto& t : tickers) {
        if (t.symbol.size() < 5 || t.symbol.substr(t.symbol.size() - 4) != "USDT") continue;
        auto it = ins.find(t.symbol);
        if (it == ins.end() || !it->second->isCrypto()) continue;
        if (t.turnover24h < 5e6) continue;
        eligible.push_back(&t);
    }
    std::sort(eligible.begin(), eligible.end(), [](const Ticker* a, const Ticker* b) { return a->turnover24h > b->turnover24h; });
    for (const Ticker* t : eligible) {
        if (static_cast<int>(out.size()) >= count) break;
        out.push_back(t->symbol);
    }
    if (note && static_cast<int>(out.size()) < count)
        *note = "only " + std::to_string(out.size()) + " USDT perpetuals trade 5M USDT a day or more";
    return out;
}

void sortRows(std::vector<Reading>& rows) {
    if (!rows.empty() && rows.front().gainers) {
        std::stable_sort(rows.begin(), rows.end(), [](const Reading& a, const Reading& b) {
            const double ca = a.chanceLong, cb = b.chanceLong;
            if ((ca >= 0) != (cb >= 0)) return ca >= 0;
            if (ca != cb) return ca > cb;
            return a.symbol < b.symbol;
        });
        return;
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Reading& a, const Reading& b) {
        const bool ca = a.call.open, cb = b.call.open;
        if (ca != cb) return ca;
        if (ca && a.call.chance != b.call.chance) return a.call.chance > b.call.chance;
        return a.symbol < b.symbol;
    });
}

// ---------------------------------------------------------------------------

Scanner::~Scanner() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
}

std::string Scanner::status() const {
    std::lock_guard lock(mu_);
    return status_;
}

std::optional<Scanner::Result> Scanner::result() const {
    std::lock_guard lock(mu_);
    return result_;
}

void Scanner::start(std::string marketRest, int count, std::string list, int tfIndex, odds::Settings os) {
    run(std::move(marketRest), count, std::move(list), tfIndex, os, false, 0, 0);
}

void Scanner::startGainers(std::string marketRest, int count, std::string list, double minChance, double stopMoves) {
    run(std::move(marketRest), count, std::move(list), 5, {}, true, minChance, stopMoves);
}

void Scanner::run(std::string marketRest, int count, std::string list, int tfIndex, odds::Settings os, bool gainers, double minChance,
                  double stopMoves) {
    if (busy_) return;
    if (th_.joinable()) th_.join();
    cancel_ = false;
    busy_ = true;
    progress_ = 0;
    {
        std::lock_guard lock(mu_);
        status_ = "loading the list of USDT perpetuals...";
    }
    th_ = std::thread([this, marketRest = std::move(marketRest), count, list = std::move(list), tfIndex, os, gainers, minChance, stopMoves] {
        Result res;
        res.tfIndex = tfIndex;
        auto setStatus = [&](const std::string& s) {
            std::lock_guard lock(mu_);
            status_ = s;
        };
        bybit::Rest rest(marketRest);
        std::string err;
        auto tickers = rest.tickers(Category::Linear, &err);
        auto instruments = rest.instruments(Category::Linear, &err);
        std::vector<std::string> symbols;
        if (instruments.empty()) res.error = "could not load the list of markets: " + err;
        else symbols = pickSymbols(tickers, instruments, count, list, &res.note);
        if (res.error.empty() && symbols.empty()) res.error = "no market to read (check the symbols)";
        // Each market's history, a few at a time.
        const Timeframe& tf = kTimeframes[static_cast<size_t>(tfIndex)];
        const int want = gainers ? gainers::kHistoryHours : historyBars(tfIndex);
        std::vector<Reading> rows(symbols.size());
        std::atomic<size_t> next{0}, done{0};
        auto work = [&] {
            for (size_t k; (k = next++) < symbols.size() && !cancel_;) {
                std::string e;
                auto bars = bt::fetchHistory(marketRest, Category::Linear, symbols[k], tf, want, &cancel_, &e);
                while (!bars.empty() && bars.back().t + tf.seconds > nowSeconds()) bars.pop_back();  // forming bar
                if (gainers && (!bars.empty() || e.empty())) {
                    rows[k] = readGainers(symbols[k], bars, minChance, stopMoves);
                } else if (bars.size() < 300) {
                    rows[k].symbol = symbols[k];
                    rows[k].tfIndex = tfIndex;
                    rows[k].bars = static_cast<int>(bars.size());
                    rows[k].gainers = gainers;
                    rows[k].error = "could not download its history" + (e.empty() ? std::string() : ": " + e);
                } else {
                    rows[k] = read(symbols[k], tfIndex, bars, os);
                }
                const size_t d = ++done;
                progress_ = static_cast<float>(d) / static_cast<float>(symbols.size());
                setStatus("read " + std::to_string(d) + " of " + std::to_string(symbols.size()) + " markets (" + symbols[k] + ")");
            }
        };
        if (res.error.empty()) {
            setStatus("reading " + std::to_string(symbols.size()) + " markets on " + tf.label + "...");
            std::vector<std::thread> pool;
            for (size_t t = 0; t < std::min<size_t>(4, symbols.size()); ++t) pool.emplace_back(work);
            for (auto& t : pool) t.join();
        }
        if (cancel_ && res.error.empty()) res.error = "cancelled";
        if (res.error.empty()) {
            sortRows(rows);
            res.rows = std::move(rows);
        }
        res.finishedAt = nowSeconds();
        {
            std::lock_guard lock(mu_);
            status_ = res.error.empty() ? "done" : res.error;
            result_ = std::move(res);
        }
        progress_ = 1;
        busy_ = false;
    });
}

}  // namespace cw::oddswatch
