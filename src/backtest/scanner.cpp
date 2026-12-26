#include "backtest/scanner.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <mutex>
#include <thread>
#include <memory>

#include "backtest/library.hpp"
#include "bybit/rest.hpp"
#include "indicators/indicators.hpp"
#include "indicators/pulse.hpp"
#include "core/util.hpp"

namespace cw::bt {

using json = nlohmann::json;

const PairResult* ScanResult::find(const std::string& symbol) const {
    for (const auto& p : pairs)
        if (p.symbol == symbol) return &p;
    return nullptr;
}

double kellyRiskPct(const Result& r, double fraction, double capPct) {
    if (r.trades.size() < 5) return 0;
    double sum = 0, sumSq = 0;
    for (const auto& t : r.trades) {
        sum += t.r;
        sumSq += t.r * t.r;
    }
    double n = static_cast<double>(r.trades.size());
    double mean = sum / n, meanSq = sumSq / n;
    if (mean <= 0 || meanSq <= 0) return 0;
    double kelly = mean / meanSq;  // growth-optimal share of equity to risk per trade
    return std::clamp(kelly * fraction * 100.0, 0.0, capPct);
}

namespace {

std::string statsText(const Stats& s) {
    std::ostringstream o;
    o << s.trades << " trades, net " << (s.netPct >= 0 ? "+" : "") << fmt(s.netPct, 1) << "%, max DD "
      << fmt(s.maxDrawdownPct, 1) << "%, win " << fmt(s.winRate, 0) << "%";
    return o.str();
}

std::string scanSystemPrompt() {
    return "You are the risk manager of an automated crypto trading system. A backtesting engine has already "
           "validated rule-based strategies on some Bybit USDT perpetuals: each was chosen on development data, beat "
           "a luck bar measured on shuffled prices, survived nudged settings and made money on a final test it was "
           "never chosen on. You receive those pairs with live market stats and recent news headlines. Decide which "
           "of them are safe to trade NOW: skip a pair only for a concrete reason such as threatening news "
           "(delisting, hack, exchange maintenance, regulatory action, extreme event), a market that just changed "
           "character, or poor liquidity. Give each pair a weight between 0 and 1.5 for how much of the normal risk "
           "it deserves. Base everything on the data given; say plainly when news is unclear. Write reasons for a "
           "learner: short and concrete.";
}

std::string scanSchema(const std::vector<std::string>& symbols) {
    json pick = {{"type", "object"},
                 {"properties",
                  {{"symbol", {{"type", "string"}, {"enum", symbols}}},
                   {"trade", {{"type", "boolean"}}},
                   {"weight", {{"type", "number"}}},
                   {"reason", {{"type", "string"}}}}},
                 {"required", {"symbol", "trade", "weight", "reason"}},
                 {"additionalProperties", false}};
    json schema = {{"type", "object"},
                   {"properties", {{"notes", {{"type", "string"}}}, {"picks", {{"type", "array"}, {"items", pick}}}}},
                   {"required", {"notes", "picks"}},
                   {"additionalProperties", false}};
    return schema.dump();
}

// One timeframe and bar type of one pair.
struct Series {
    int tfIndex = 5;
    BarSource src;
    const std::vector<Candle>* candles = nullptr;  // the real candles of the timeframe
    SignalSeries sig;                              // the bars the signals are read on
    Config cfg;
    std::unique_ptr<Evaluator> ev;
};

// A series' evaluator holds every indicator line its strategies read, so it is
// only built while the series is being tested and freed right after: a scan of
// every timeframe and bar type has hundreds of series and keeping them all used
// gigabytes (a phone ran out of memory).
Evaluator& evOf(Series& se) {
    if (!se.ev) {
        if (!se.src.plain() && se.sig.bars.empty()) se.sig = makeSignalSeries(*se.candles, se.src);
        se.ev = se.src.plain() ? std::make_unique<Evaluator>(*se.candles)
                               : std::make_unique<Evaluator>(se.sig.bars, *se.candles, se.sig.realIndex);
    }
    return *se.ev;
}

void release(Series& se) {
    se.ev.reset();
    se.sig = SignalSeries{};
}

// Candidates keep their numbers only: the trade list and the equity at every bar
// are dropped (the pair's best is run again in full at the end).
void slim(Result& r) {
    std::vector<Trade>().swap(r.trades);
    std::vector<double>().swap(r.equity);
}

// Candidates kept per pair once it is ranked: enough for the tailoring prompt
// and later re-ranking, without thousands of strategy copies per pair.
constexpr size_t kKeepCandidates = 40;

// Everything the scan keeps about one pair while it works.
struct PairWork {
    Ticker ticker;
    std::vector<std::unique_ptr<std::vector<Candle>>> reals;  // real candles per timeframe
    std::vector<std::unique_ptr<Series>> series;  // pointers: evaluators refer to the bars
    std::vector<Candidate> cands;
    double luck = 0;
    bool ok = false;
    std::vector<std::string> notes;
    int droppedChecked = 0;  // candidates that passed the checks but were let go to save memory
    PairResult pr;
    Series* of(const Candidate& c) { return series[static_cast<size_t>(c.series)].get(); }
};

// Ranks candidates from several timeframes of one pair against the pair's
// luck bar (development data only), checking nudged settings for the best.
void rankPair(PairWork& w, int robustTop = 6) {
    for (auto& c : w.cands) {
        Series* s = w.of(c);
        c.result.luckThreshold = w.luck;
        applyGates(c.result, s->cfg);
    }
    auto byKey = [](const Candidate& a, const Candidate& b) { return a.result.rankKey > b.result.rankKey; };
    std::stable_sort(w.cands.begin(), w.cands.end(), byKey);
    int checked = 0;
    for (auto& c : w.cands) {
        if (checked >= robustTop) break;
        if (!(c.result.passesDev && c.result.beatsLuck)) continue;
        Series* s = w.of(c);
        if (c.result.robustShare < 0) {
            checkRobustness(c.spec, evOf(*s), s->cfg, c.result);
            release(*s);
        }
        applyGates(c.result, s->cfg);
        ++checked;
    }
    std::stable_sort(w.cands.begin(), w.cands.end(), byKey);
}

// Keeps the best candidates of a ranked pair (and the best few on the best
// one's series, for the tailoring prompt) and lets the rest go.
void prune(PairWork& w) {
    if (w.cands.size() <= kKeepCandidates) return;
    const int bestSeries = w.cands.front().series;
    std::vector<Candidate> keep;
    int sameSeries = 0;
    for (size_t i = 0; i < w.cands.size(); ++i) {
        auto& c = w.cands[i];
        bool mine = c.series == bestSeries && sameSeries < 8;
        if (i < kKeepCandidates || mine) {
            sameSeries += c.series == bestSeries ? 1 : 0;
            keep.push_back(std::move(c));
        } else if (c.result.passesDev && c.result.beatsLuck) {
            ++w.droppedChecked;
        }
    }
    w.cands = std::move(keep);
}

void fillResult(PairWork& w) {
    auto& pr = w.pr;
    const Candidate& top = w.cands.front();  // the single best on development data; its holdout decides
    pr.best = top;
    // Run it again in full: sizing needs its trades and the charts its equity.
    Series& se = *w.of(top);
    Result full = run(top.spec, evOf(se), se.cfg);
    release(se);
    full.luckThreshold = top.result.luckThreshold;
    full.robustShare = top.result.robustShare;
    full.robustMedian = top.result.robustMedian;
    full.robust = top.result.robust;
    applyGates(full, se.cfg);
    pr.best.result = std::move(full);
    pr.tfIndex = pr.best.tfIndex;
    pr.source = pr.best.source;
    pr.luck = w.luck;
    pr.checkedCount = w.droppedChecked;
    for (const auto& c : w.cands)
        if (c.result.passesDev && c.result.beatsLuck) ++pr.checkedCount;
}

int threadsFor(const ScanSettings& s, size_t jobs) {
#if defined(__ANDROID__)
    // A phone has less memory and gets hot: fewer pairs at once.
    constexpr int kMaxThreads = 4;
#else
    constexpr int kMaxThreads = 8;
#endif
    const int threads = s.threads > 0 ? s.threads : std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, kMaxThreads);
    return std::min<int>(threads, static_cast<int>(jobs));
}

// Calls job(0) .. job(n - 1), several at once.
void inParallel(size_t n, int threads, const std::function<void(size_t)>& job) {
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t k = next++; k < n; k = next++) job(k);
    };
    std::vector<std::thread> pool;
    for (int i = 0; i < threads; ++i) pool.emplace_back(work);
    for (auto& t : pool) t.join();
}

// One rule on every one of the most traded coins, for ScanRules::EveryCoin. Nothing is judged coin by
// coin: over 2024-26 the three pairs a scan picked with this rule made nothing, all 20 coins together
// did (docs/methods-study.md). `markets`: what may be traded, most traded in the last 24 hours first.
void takeEveryCoin(ScanResult& out, const std::string& marketRest, const ScanSettings& s, std::vector<Ticker> markets,
                   const std::map<std::string, Instrument>& insMap, const std::function<bool()>& cancelled,
                   const std::atomic<bool>* cancel, const Progress& report) {
    const Timeframe& tf = kTimeframes[static_cast<size_t>(kEveryCoinTf)];
    out.everyCoin = true;
    out.tfIndices = {kEveryCoinTf};
    out.tfIndex = kEveryCoinTf;
    out.timeframe = tf.label;
    const bool own = !s.symbols.empty();
    const size_t want = own ? markets.size() : static_cast<size_t>(std::max(1, s.universe));
    const auto rule = libraryStrategy(kHiLoStrategy);

    // The turnover of the last 30 days ranks the coins, as in the tests: one day's changes too much.
    // Read for the busiest 200 of the last 24 hours, which hold the 20 busiest of 30 days (in the
    // tests' data one of them was missing on 1 day in 25).
    if (!own) markets.resize(std::min(markets.size(), std::max<size_t>(200, 4 * want)));
    struct Coin {
        Ticker ticker;
        double dayTurnover = 0;
        size_t days = 0;
        std::string error;
    };
    std::vector<Coin> coins(markets.size());
    std::atomic<size_t> read{0};
    const int threads = threadsFor(s, markets.size());
    report("reading 30 days of turnover of " + std::to_string(markets.size()) + " coins...", 0.05f);
    inParallel(markets.size(), threads, [&](size_t k) {
        Coin& c = coins[k];
        c.ticker = markets[k];
        if (cancelled()) return;
        bybit::Rest rest(marketRest);
        std::vector<Candle> days;
        for (int attempt = 0; attempt < 4 && days.empty() && !cancelled(); ++attempt) {
            if (attempt > 0) std::this_thread::sleep_for(std::chrono::milliseconds(700 * attempt));
            c.error.clear();
            days = rest.klines(Category::Linear, c.ticker.symbol, "D", 0, 60, &c.error);
            if (days.empty() && c.error.empty()) break;  // nothing traded yet
        }
        while (!days.empty() && days.back().t + 86400 > nowSeconds()) days.pop_back();  // today
        c.days = days.size();
        const size_t n = std::min<size_t>(30, days.size());
        for (size_t i = days.size() - n; i < days.size(); ++i) c.dayTurnover += days[i].turnover / 30;
        report("read the turnover of " + std::to_string(++read) + " of " + std::to_string(markets.size()) + " coins",
               0.05f + 0.35f * static_cast<float>(read.load()) / static_cast<float>(markets.size()));
    });
    if (cancelled()) return;
    if (!own) {
        // A coin that could not be read has no rank: a few are named, more than that and the list is not to be trusted.
        std::vector<std::string> unread;
        for (const Coin& c : coins)
            if (!c.error.empty()) unread.push_back(c.ticker.symbol + ": left out this time, its turnover could not be read (" + c.error + ")");
        if (unread.size() * 20 > coins.size()) {
            out.error = "the turnover of " + std::to_string(unread.size()) + " of " + std::to_string(coins.size()) + " coins could not be read (" + unread.front() + ")";
            return;
        }
        out.warnings = std::move(unread);
        coins.erase(std::remove_if(coins.begin(), coins.end(), [](const Coin& c) { return !c.error.empty(); }), coins.end());
        std::stable_sort(coins.begin(), coins.end(), [](const Coin& a, const Coin& b) { return a.dayTurnover > b.dayTurnover; });
    }

    // Down the list until enough coins are taken; one left out makes room for the next.
    for (size_t at = 0; at < coins.size() && out.picks.size() < want && !cancelled();) {
        const size_t n = std::min(coins.size() - at, want - out.picks.size());
        std::vector<PairResult> got(n);
        std::vector<std::string> notes(n);
        inParallel(n, threads, [&](size_t k) {
            const Coin& c = coins[at + k];
            const std::string& sym = c.ticker.symbol;
            if (cancelled()) return;
            if (!c.error.empty()) {
                notes[k] = sym + ": left out this time, its history could not be downloaded (" + c.error + ")";
                return;
            }
            std::string err;
            std::vector<Candle> candles;
            if (c.days * 86400.0 >= kEveryCoinMinBars * tf.seconds)
                candles = fetchHistory(marketRest, Category::Linear, sym, tf, kEveryCoinBars, cancel, &err);
            if (static_cast<int>(candles.size()) < kEveryCoinMinBars) {
                notes[k] = sym + (err.empty() ? ": left out, listed less than " + std::to_string(kEveryCoinMinBars * tf.seconds / 86400) + " days ago"
                                              : ": left out this time, its history could not be downloaded (" + err + ")");
                return;
            }
            PairResult& pr = got[k];
            pr.symbol = sym;
            pr.ins = insMap.at(sym);
            pr.ticker = c.ticker;
            pr.dayTurnover = c.dayTurnover;
            pr.tfIndex = kEveryCoinTf;
            pr.seriesTested = pr.timeframesTested = 1;
            pr.riskPct = s.maxRiskPct;
            // What the rule made on this coin lately: to look at, not to choose by.
            Config cfg = s.bt;
            if (c.ticker.turnover24h < 100e6) cfg.slippagePct = std::max(cfg.slippagePct, 0.05);
            cfg.funding = bybit::Rest(marketRest).fundingHistory(sym, static_cast<int64_t>(candles.front().t * 1000),
                                                                 static_cast<int64_t>(nowSeconds() * 1000), nullptr);
            Evaluator ev(candles);
            pr.best = LabEntry{*rule, run(*rule, ev, cfg), 0};
            pr.best.result.verdict = "Not judged on its own: the rule is traded on every big coin, as it was tested.";
            const size_t last = candles.size() - 1, week = static_cast<size_t>(7 * 86400 / tf.seconds);
            pr.buyHoldPct = buyAndHoldPct(candles, 0, last);
            pr.weekMovePct = (candles[last].c / candles[last - week].c - 1.0) * 100.0;
            // A small balance: the smallest order may already be more than the risk allows.
            const double px = candles[last].c;
            double stop = 0, target = 0;
            if (s.equity > 0 && tradeLevels(*rule, ev, last, true, px, &stop, &target)) {
                const double size = s.equity * s.maxRiskPct / 100.0 * px / (px - stop);
                const double least = std::max({pr.ins.minNotional, pr.ins.minOrderQty * px, pr.ins.qtyStep * px});
                if (least > size)
                    pr.skipReason = "its smallest order, " + fmt(least, 2) + " USDT, is too big for " + fmt(s.maxRiskPct, 2) + "% risk of your balance (" +
                                    fmt(size, 2) + " USDT)";
            }
        });
        at += n;
        if (cancelled()) return;
        for (size_t k = 0; k < n; ++k) {
            if (!notes[k].empty()) {
                out.warnings.push_back(notes[k]);
                continue;
            }
            if (got[k].skipReason.empty()) {
                got[k].picked = true;
                out.picks.push_back(got[k].symbol);
                const double m = got[k].ticker.turnover24h / 1e6;
                out.turnoverUsedMillions = out.picks.size() == 1 ? m : std::min(out.turnoverUsedMillions, m);
            }
            out.pairs.push_back(std::move(got[k]));
        }
        report("read " + std::to_string(out.picks.size()) + " of " + std::to_string(want) + " coins",
               0.4f + 0.6f * static_cast<float>(out.picks.size()) / static_cast<float>(want));
    }
    if (out.picks.empty())
        out.error = out.pairs.empty() ? "no coin has enough history" : "the balance is too small for the smallest order of every coin";
}

}  // namespace

ScanResult runScan(const std::string& marketRest, const ScanSettings& s, const ClaudeRequest& aiBase,
                   const std::string& aiName, const std::atomic<bool>* cancel, const Progress& progress) {
    ScanResult out;
    std::vector<int> tfs = s.tfIndices.empty() ? std::vector<int>{s.tfIndex} : s.tfIndices;
    for (int& t : tfs) t = std::clamp(t, 0, static_cast<int>(kTimeframes.size()) - 1);
    out.tfIndices = tfs;
    out.tfIndex = tfs.front();
    out.timeframe = tfs.size() == 1 ? std::string(kTimeframes[static_cast<size_t>(tfs.front())].label)
                                    : std::string(kTimeframes[static_cast<size_t>(*std::min_element(tfs.begin(), tfs.end()))].label) + "-" +
                                          kTimeframes[static_cast<size_t>(*std::max_element(tfs.begin(), tfs.end()))].label;
    std::mutex reportMu;
    auto report = [&](const std::string& st, float p) {
        std::lock_guard lock(reportMu);
        if (progress) progress(st, p);
    };
    auto cancelled = [&] { return cancel && cancel->load(); };

    // 1) Universe.
    report("loading the list of USDT perpetuals...", 0.01f);
    bybit::Rest rest(marketRest);
    std::string err;
    auto tickers = rest.tickers(Category::Linear, &err);
    auto instruments = rest.instruments(Category::Linear, &err);
    if (tickers.empty() || instruments.empty()) {
        out.error = "could not load market list: " + err;
        return out;
    }
    std::map<std::string, Instrument> insMap;
    for (auto& i : instruments) insMap[i.symbol] = i;
    std::vector<Ticker> universe;
    if (!s.symbols.empty()) {
        for (const auto& sym : s.symbols)
            for (const auto& t : tickers)
                if (t.symbol == sym && insMap.count(sym)) universe.push_back(t);
    } else {
        const bool every = s.rules == ScanRules::EveryCoin;  // ranked later, by 30 days: only the smallest are left out here
        double floor = every || s.turnoverFloorMillions > 0 ? std::min(every ? 5.0 : s.turnoverFloorMillions, s.minTurnoverMillions) : s.minTurnoverMillions;
        std::vector<Ticker> eligible;
        for (const auto& t : tickers) {
            if (t.symbol.size() < 5 || t.symbol.substr(t.symbol.size() - 4) != "USDT") continue;
            if (!insMap.count(t.symbol)) continue;
            if (s.cryptoOnly && !insMap[t.symbol].isCrypto()) continue;
            eligible.push_back(t);
        }
        std::sort(eligible.begin(), eligible.end(), [](const Ticker& a, const Ticker& b) { return a.turnover24h > b.turnover24h; });
        for (const auto& t : eligible) {
            if (static_cast<int>(universe.size()) >= s.universe && !every) break;
            if (t.turnover24h < floor * 1e6) break;
            universe.push_back(t);
        }
        out.turnoverUsedMillions = universe.empty() ? s.minTurnoverMillions : universe.back().turnover24h / 1e6;
        int atMin = 0;
        for (const auto& t : eligible) atMin += t.turnover24h >= s.minTurnoverMillions * 1e6 ? 1 : 0;
        if (static_cast<int>(universe.size()) > atMin && !every)
            out.warnings.push_back("only " + std::to_string(atMin) + " pairs trade " + fmt(s.minTurnoverMillions, 0) +
                                   "M USDT a day, so the minimum was lowered to " + fmt(out.turnoverUsedMillions, 1) +
                                   "M to scan " + std::to_string(universe.size()) + " pairs");
    }
    if (universe.empty()) {
        out.error = "no symbols match the filter (lower the turnover minimum or list symbols yourself)";
        return out;
    }
    if (s.rules == ScanRules::EveryCoin) {
        takeEveryCoin(out, marketRest, s, std::move(universe), insMap, cancelled, cancel, report);
        report("done", 1.0f);
        out.finishedAt = nowSeconds();
        return out;
    }

    // 2) Backtest every pair on every timeframe, in parallel.
    // The built-in strategies, less the signal charts switched off (and the Forecast chart's
    // calls, which did not pay out of sample, and strategies that add units, which only the backtest does).
    std::vector<Spec> lib;
    for (auto& spec : libraryStrategies()) {
        const std::string chart = chartSignalOf(spec);
        if ((chart == "compass" && !s.searchCompass) || (chart == "tide" && !s.searchTide) ||
            (chart == "proof" && !s.searchProof) || (chart == "odds" && !s.searchOdds) || chart == "forecast" ||
            spec.pyramid.units > 1 ||  // adding units is backtest-only
            (s.rules == ScanRules::Trend && !isTrendRule(spec.name)) ||
            (!s.only.empty() && std::find(s.only.begin(), s.only.end(), spec.name) == s.only.end()))
            continue;
        lib.push_back(std::move(spec));
    }
    std::vector<PairWork> works(universe.size());
    std::atomic<size_t> nextPair{0}, donePairs{0};
    auto worker = [&] {
        for (;;) {
            size_t k = nextPair++;
            if (k >= universe.size() || cancelled()) return;
            PairWork& w = works[k];
            w.ticker = universe[k];
            const std::string& sym = w.ticker.symbol;
            // History on each timeframe.
            for (size_t ti = 0; ti < tfs.size() && !cancelled(); ++ti) {
                const Timeframe& tf = kTimeframes[static_cast<size_t>(tfs[ti])];
                std::string e;
                auto candles = fetchHistory(marketRest, Category::Linear, sym, tf, s.bars, cancel, &e);
                if (ti == 0 && candles.size() < std::max<size_t>(500, static_cast<size_t>(s.bars * s.minHistoryShare))) {
                    if (!e.empty())
                        w.notes.push_back(sym + ": skipped this scan, the " + tf.label + " history download failed (" + e + ")");
                    else
                        w.notes.push_back(sym + ": skipped, only " + std::to_string(candles.size()) + " " + tf.label +
                                          " bars of history (recently listed coins are too risky to judge)");
                    break;
                }
                if (static_cast<int>(candles.size()) < s.minBars) continue;
                // Every bar type to search, built from the same real candles.
                w.reals.push_back(std::make_unique<std::vector<Candle>>(std::move(candles)));
                const auto* real = w.reals.back().get();
                for (BarSource::Kind kind : s.barKinds) {
                    auto ser = std::make_unique<Series>();
                    ser->tfIndex = tfs[ti];
                    ser->candles = real;
                    ser->src.kind = kind;
                    if (kind == BarSource::Kind::Renko) {
                        // The chart's default box: ATR 14 on the tick grid, at least 0.02% of the price.
                        double box = ind::renkoAtrBox(*real, 14);
                        const auto& ins = insMap[sym];
                        if (ins.tickSize > 0) box = std::max(ins.tickSize, roundToStep(box, ins.tickSize));
                        ser->src.renkoBox = std::max(box, real->back().c * 0.0002);
                    } else if (kind == BarSource::Kind::Volume) {
                        // The chart's default: each volume candle holds an average candle's volume.
                        ser->src.barVolume = ind::averageCandleVolume(*real);
                        if (!(ser->src.barVolume > 0)) continue;  // no volume reported
                    } else if (kind == BarSource::Kind::Pulse) {
                        // The chart's default: each pulse candle moves as much as 4 average candles.
                        ser->src.pulseUnit = pulse::unitFor(*real, pulse::kDefaultSize);
                        if (!(ser->src.pulseUnit > 0)) continue;  // no price movement
                    }
                    if (!ser->src.plain()) {
                        ser->sig = makeSignalSeries(*real, ser->src);
                        if (ser->sig.bars.size() < 150) continue;  // too few bricks / volume or pulse candles to judge
                    }
                    w.series.push_back(std::move(ser));
                }
            }
            if (w.series.empty() || cancelled()) {
                ++donePairs;
                continue;
            }
            // Costs: real funding history over the longest series, more slippage when thinly traded.
            double from = w.series.front()->candles->front().t;
            for (auto& se : w.series) from = std::min(from, se->candles->front().t);
            bybit::Rest frest(marketRest);
            auto funding = frest.fundingHistory(sym, static_cast<int64_t>(from * 1000), static_cast<int64_t>(nowSeconds() * 1000), nullptr);
            for (auto& se : w.series) {
                se->cfg = s.bt;
                se->cfg.funding = funding;
                if (w.ticker.turnover24h < 100e6) se->cfg.slippagePct = std::max(se->cfg.slippagePct, 0.05);
            }
            // Library on every timeframe and bar type; the pair's luck bar is the best any
            // of them reaches on shuffled prices, so the wide search keeps luck out.
            unsigned seed = 1234;
            for (char ch : sym) seed = seed * 31 + static_cast<unsigned char>(ch);
            for (size_t si = 0; si < w.series.size(); ++si) {
                if (cancelled()) break;
                Series& se = *w.series[si];
                Evaluator& ev = evOf(se);
                for (const auto& spec : lib) {
                    Candidate c{spec, run(spec, ev, se.cfg), 0};
                    slim(c.result);
                    c.tfIndex = se.tfIndex;
                    c.series = static_cast<int>(si);
                    c.source = se.src;
                    w.cands.push_back(std::move(c));
                }
                release(se);
                unsigned sseed = seed + static_cast<unsigned>(se.tfIndex) * 101u + static_cast<unsigned>(se.src.kind) * 7u;
                w.luck = std::max(w.luck, luckThreshold(*se.candles, lib, se.cfg, 5, sseed, se.src));
                if (w.series.size() > 1)
                    report("backtesting " + sym + ": " + std::to_string(si + 1) + " of " + std::to_string(w.series.size()) +
                               " timeframe and bar series (" + std::to_string(donePairs.load()) + " of " +
                               std::to_string(universe.size()) + " pairs done)",
                           0.05f + 0.6f * static_cast<float>(donePairs.load()) / universe.size());
            }
            if (cancelled() || w.cands.empty()) {
                ++donePairs;
                continue;
            }
            rankPair(w);
            prune(w);
            PairResult& pr = w.pr;
            pr.symbol = sym;
            pr.ins = insMap[sym];
            pr.ticker = w.ticker;
            pr.timeframesTested = static_cast<int>(w.reals.size());
            pr.seriesTested = static_cast<int>(w.series.size());
            const auto& base = *w.series.front()->candles;
            const Timeframe& btf = kTimeframes[static_cast<size_t>(w.series.front()->tfIndex)];
            pr.buyHoldPct = buyAndHoldPct(base, 0, base.size() - 1);
            size_t week = static_cast<size_t>(7 * 86400 / btf.seconds);
            if (base.size() > week + 1) pr.weekMovePct = (base.back().c / base[base.size() - 1 - week].c - 1.0) * 100.0;
            fillResult(w);
            if (std::fabs(pr.weekMovePct) > s.maxWeekMovePct)
                pr.skipReason = "moved " + fmt(pr.weekMovePct, 0) + "% in 7 days (too hot to trust a backtest)";
            w.ok = true;
            size_t done = ++donePairs;
            report("backtested " + std::to_string(done) + " of " + std::to_string(universe.size()) + " pairs (" + sym + ": " +
                       std::to_string(w.reals.size()) + " timeframes, " + std::to_string(w.series.size()) + " bar series)",
                   0.05f + 0.6f * static_cast<float>(done) / universe.size());
        }
    };
    const int threads = threadsFor(s, universe.size());
    report("backtesting " + std::to_string(universe.size()) + " pairs on " + std::to_string(tfs.size()) + " timeframe" +
               (tfs.size() > 1 ? "s" : "") + " with " + std::to_string(threads) + " threads...",
           0.05f);
    {
        std::vector<std::thread> pool;
        for (int i = 0; i < threads; ++i) pool.emplace_back(worker);
        for (auto& t : pool) t.join();
    }
    if (cancelled()) return out;
    std::vector<PairWork*> ready;
    for (auto& w : works) {
        for (auto& n : w.notes) out.warnings.push_back(n);
        if (w.ok) ready.push_back(&w);
    }
    if (ready.empty()) {
        out.error = "no pair had enough history";
        return out;
    }
    auto devOrder = [&] {
        std::stable_sort(ready.begin(), ready.end(),
                         [](const PairWork* a, const PairWork* b) { return a->pr.best.result.rankKey > b->pr.best.result.rankKey; });
    };
    devOrder();

    // 3) Strategies tailored by the AI to the most promising pairs (development data only).
    if (s.tailorPairs > 0 && !cancelled()) {
        std::vector<std::string> ids;
        for (const auto& d : ind::registry()) ids.push_back(d.id);
        // Targets: pairs whose best strategy does not yet pass the development checks
        // (a pair that passes them already has its candidate, and its holdout decides),
        // closest to passing first, skipping pairs that cannot be picked anyway.
        // Only development results are used to choose, never the holdout.
        std::vector<PairWork*> targets;
        for (auto* w : ready) {
            const auto& r = w->pr.best.result;
            bool passesAllDev = r.passesDev && r.beatsLuck && r.robust;
            if (!passesAllDev && w->pr.skipReason.empty()) targets.push_back(w);
        }
        size_t count = std::min<size_t>(static_cast<size_t>(s.tailorPairs), targets.size());
        std::atomic<size_t> nextT{0}, doneT{0};
        std::mutex outMu;
        auto tailor = [&] {
            for (;;) {
                size_t k = nextT++;
                if (k >= count || cancelled()) return;
                PairWork& w = *targets[k];
                const int si = w.pr.best.series;
                Series* se = w.series[static_cast<size_t>(si)].get();
                const Timeframe& tf = kTimeframes[static_cast<size_t>(se->tfIndex)];
                std::vector<Candidate> sameTf;
                for (const auto& c : w.cands)
                    if (c.series == si) sameTf.push_back(c);
                ClaudeRequest ai = aiBase;
                ai.systemPrompt = labSystemPrompt();
                ai.jsonSchema = proposalSchema(ids);
                ai.prompt = tailorPrompt(w.ticker.symbol, tf, *se->candles, se->cfg, sameTf, s.tailorIdeas, se->src);
                ai.timeoutSec = std::max(ai.timeoutSec, 420);
                ClaudeResult res = runAi(ai, cancel);
                std::vector<std::string> notes;
                int added = 0;
                if (!res.ok) {
                    notes.push_back(aiName + " could not design strategies for " + w.ticker.symbol + ": " + res.error);
                } else {
                    for (const auto& sj : res.structured.value("strategies", json::array())) {
                        std::string e;
                        auto spec = parseSpec(sj, &e);
                        if (!spec) continue;
                        spec->source = aiName;
                        Candidate c{*spec, run(*spec, evOf(*se), se->cfg), 1};
                        slim(c.result);
                        c.tfIndex = se->tfIndex;
                        c.series = si;
                        c.source = se->src;
                        w.cands.push_back(std::move(c));
                        ++added;
                    }
                    release(*se);
                    rankPair(w);
                    prune(w);
                    fillResult(w);
                    w.pr.tailored = true;
                    notes.push_back(aiName + " designed " + std::to_string(added) + " strategies for " + w.ticker.symbol + " " +
                                    tf.label + (se->src.plain() ? "" : " " + se->src.label()) + (w.pr.best.round > 0 ? "; one is now its best: " + w.pr.best.spec.name
                                                                     : "; none beat the built-in best"));
                }
                std::lock_guard lock(outMu);
                out.aiCost += res.costUsd;
                out.aiTokens += res.inputTokens + res.outputTokens;
                for (auto& n : notes) out.warnings.push_back(n);
                size_t d = ++doneT;
                report(aiName + " designed strategies for " + std::to_string(d) + " of " + std::to_string(count) + " pairs",
                       0.66f + 0.12f * static_cast<float>(d) / count);
            }
        };
        report("asking " + aiName + " to design strategies for the " + std::to_string(count) +
                   " most promising pairs... this can take a few minutes",
               0.66f);
        std::vector<std::thread> pool;
        for (size_t i = 0; i < std::min<size_t>(3, count); ++i) pool.emplace_back(tailor);
        if (count == 0) report("no pair needs tailored strategies", 0.78f);
        for (auto& t : pool) t.join();
        if (cancelled()) return out;
        devOrder();
    }
    for (auto* w : ready) out.pairs.push_back(w->pr);

    // 4) News.
    if (s.useNews) {
        report("reading crypto news...", 0.8f);
        std::vector<std::string> errs;
        auto all = news::sharedFeed().get(600, &errs);
        for (const auto& e : errs) out.warnings.push_back("news source failed: " + e);
        out.marketNews = news::latest(all, 10);
        for (auto& p : out.pairs) p.news = news::forCoin(all, p.ins.base, 5);
    }

    // 5) AI review of the validated pairs (news, liquidity, market change).
    std::vector<PairResult*> valid;
    for (auto& p : out.pairs)
        if (p.best.result.validated) valid.push_back(&p);
    if (s.useAi && !valid.empty() && !cancelled()) {
        report("asking " + aiName + " to review the validated pairs" + std::string(s.useNews ? " with the news" : "") + "...", 0.85f);
        std::vector<std::string> symbols;
        for (auto* p : valid) symbols.push_back(p->symbol);
        std::ostringstream o;
        double now = nowSeconds();
        o << "## Validated pairs (" << out.timeframe << " scan; fees, slippage and funding included)\n";
        for (auto* p : valid) {
            o << "\n### " << p->symbol << " on " << kTimeframes[static_cast<size_t>(p->tfIndex)].label << "\n";
            o << "Last " << fmt(p->ticker.last, decimalsOf(p->ins.tickSizeStr)) << ", 24h " << fmt(p->ticker.change24hPct, 2)
              << "%, turnover " << fmtCompact(p->ticker.turnover24h) << " USDT, funding " << fmt(p->ticker.fundingRate * 100, 4)
              << "%, 7-day move " << fmt(p->weekMovePct, 1) << "%\n";
            o << "Strategy: " << p->best.spec.name << " - " << describe(p->best.spec) << "\n";
            o << "Development: " << statsText(p->best.result.train) << "\n";
            if (!p->skipReason.empty()) o << "Note: " << p->skipReason << "\n";
            if (s.useNews) o << "News mentioning " << p->ins.base << ":\n" << (p->news.empty() ? "- none found\n" : news::toPrompt(p->news, now));
        }
        if (s.useNews && !out.marketNews.empty()) o << "\n## General crypto news\n" << news::toPrompt(out.marketNews, now);
        o << "\nGive every pair a verdict: trade it now or not, and a weight.\n";
        ClaudeRequest ai = aiBase;
        ai.systemPrompt = scanSystemPrompt();
        ai.jsonSchema = scanSchema(symbols);
        ai.prompt = o.str();
        ai.timeoutSec = std::max(ai.timeoutSec, 300);
        ClaudeResult res = runAi(ai, cancel);
        out.aiCost += res.costUsd;
        out.aiTokens += res.inputTokens + res.outputTokens;
        if (!res.ok) {
            out.warnings.push_back(aiName + " review failed (" + res.error + "); using the backtest results only");
        } else {
            out.aiNotes = res.structured.value("notes", std::string());
            for (const auto& pk : res.structured.value("picks", json::array())) {
                std::string sym = pk.value("symbol", "");
                for (auto* p : valid) {
                    if (p->symbol != sym) continue;
                    p->aiKeep = pk.value("trade", true);
                    p->aiWeight = std::clamp(pk.value("weight", 1.0), 0.0, 1.5);
                    p->aiReason = pk.value("reason", "");
                }
            }
        }
    }
    std::stable_sort(out.pairs.begin(), out.pairs.end(), [](const PairResult& a, const PairResult& b) {
        if (a.best.result.validated != b.best.result.validated) return a.best.result.validated;
        return a.best.result.rankKey * a.aiWeight > b.best.result.rankKey * b.aiWeight;
    });

    // 6) Correlations, then pick and size. Two pairs that move together are
    //    really one bet, so only the better one is picked.
    std::map<std::string, const std::vector<Candle>*> base;
    for (auto* w : ready) base[w->ticker.symbol] = w->series.front()->candles;
    for (size_t i = 0; i < out.pairs.size(); ++i)
        for (size_t j = i + 1; j < out.pairs.size(); ++j) {
            double rho = correlation(*base[out.pairs[i].symbol], *base[out.pairs[j].symbol]);
            out.correlations[out.pairs[i].symbol][out.pairs[j].symbol] = rho;
            out.correlations[out.pairs[j].symbol][out.pairs[i].symbol] = rho;
        }
    for (auto& p : out.pairs) {
        p.riskPct = kellyRiskPct(p.best.result, s.kellyFraction, s.maxRiskPct) * std::min(1.0, p.aiWeight);
        p.kellyPct = kellyRiskPct(p.best.result, 1.0, 100.0) * std::min(1.0, p.aiWeight);
        bool ok = p.best.result.validated && p.aiKeep && p.aiWeight > 0 && p.riskPct > 0 && p.skipReason.empty();
        if (ok) {
            for (const auto& other : out.picks) {
                double rho = out.correlations[p.symbol][other];
                if (rho > s.maxCorrelation) {
                    p.skipReason = "moves with " + other + " (correlation " + fmt(rho, 2) + ")";
                    ok = false;
                    break;
                }
            }
        }
        if (ok && static_cast<int>(out.picks.size()) < s.picks) {
            p.picked = true;
            out.picks.push_back(p.symbol);
        }
    }
    if (out.picks.empty())
        out.warnings.push_back("No pair passed validation" + std::string(s.useAi ? " and the AI review" : "") +
                               ", so nothing is picked to trade. That is an honest result: no edge found.");
    report("done", 1.0f);
    out.finishedAt = nowSeconds();
    return out;
}

Scanner::~Scanner() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
}

void Scanner::start(std::string marketRest, ScanSettings s, ClaudeRequest ai, std::string aiName) {
    if (busy_) return;
    if (th_.joinable()) th_.join();
    busy_ = true;
    cancel_ = false;
    progress_ = 0;
    th_ = std::thread([this, marketRest, s, ai, aiName] {
        ScanResult r = runScan(marketRest, s, ai, aiName, &cancel_, [this](const std::string& st, float p) {
            progress_ = p;
            std::lock_guard lock(mu_);
            status_ = st;
        });
        if (!cancel_) {
            std::lock_guard lock(mu_);
            result_ = std::move(r);
        }
        busy_ = false;
    });
}

std::string Scanner::status() const {
    std::lock_guard lock(mu_);
    return status_;
}

std::optional<ScanResult> Scanner::take() {
    std::lock_guard lock(mu_);
    auto r = std::move(result_);
    result_.reset();
    return r;
}

}  // namespace cw::bt
