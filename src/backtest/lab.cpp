#include "backtest/lab.hpp"

#include <algorithm>
#include <chrono>
#include <thread>
#include <cmath>
#include <sstream>

#include "backtest/library.hpp"
#include "indicators/pulse.hpp"
#include "bybit/rest.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw::bt {

using json = nlohmann::json;

Lab::~Lab() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
}

void Lab::start(LabRequest req) {
    if (busy_) return;
    if (th_.joinable()) th_.join();
    busy_ = true;
    cancel_ = false;
    progress_ = 0;
    {
        std::lock_guard lock(mu_);
        status_ = "starting";
        result_.reset();
    }
    th_ = std::thread([this, req = std::move(req)]() mutable {
        try {
            runJob(std::move(req));
        } catch (const std::exception& e) {
            LabResult r;
            r.error = std::string("Strategy Lab failed: ") + e.what();
            std::lock_guard lock(mu_);
            result_ = std::move(r);
        }
        busy_ = false;
    });
}

std::string Lab::status() const {
    std::lock_guard lock(mu_);
    return status_;
}

std::optional<LabResult> Lab::take() {
    std::lock_guard lock(mu_);
    auto r = std::move(result_);
    result_.reset();
    return r;
}

void Lab::setStatus(const std::string& s, float p) {
    progress_ = p;
    std::lock_guard lock(mu_);
    status_ = s;
}

std::vector<Candle> fetchHistory(const std::string& marketRest, Category cat, const std::string& symbol,
                                 const Timeframe& tf, int bars, const std::atomic<bool>* cancel, std::string* err) {
    bybit::Rest rest(marketRest);
    std::vector<Candle> all;
    int64_t end = 0;
    while (static_cast<int>(all.size()) < bars) {
        if (cancel && cancel->load()) break;
        std::string e;
        auto page = rest.klines(cat, symbol, tf.api, end, 1000, &e);
        // A failed page (timeout, rate limit) is retried before giving up, otherwise a
        // passing hiccup would make a coin look recently listed.
        for (int attempt = 1; page.empty() && !e.empty() && attempt <= 3; ++attempt) {
            if (cancel && cancel->load()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(700 * attempt));
            e.clear();
            page = rest.klines(cat, symbol, tf.api, end, 1000, &e);
        }
        if (page.empty()) {
            if (!e.empty() && err) *err = e;
            break;
        }
        // Keep only bars older than what we already have.
        if (!all.empty()) {
            double first = all.front().t;
            page.erase(std::remove_if(page.begin(), page.end(), [&](const Candle& c) { return c.t >= first; }), page.end());
            if (page.empty()) break;
        }
        all.insert(all.begin(), page.begin(), page.end());
        end = static_cast<int64_t>(all.front().t * 1000.0) - 1;
        if (page.size() < 900) break;  // reached the listing date
    }
    // Drop the bar that is still forming.
    if (!all.empty() && all.back().t + tf.seconds > nowSeconds()) all.pop_back();
    if (static_cast<int>(all.size()) > bars) all.erase(all.begin(), all.end() - bars);
    return all;
}

namespace {

const char* kFormatDoc = R"(Strategy JSON format (the engine can only run strategies written this way):
{"name": short descriptive name,
 "direction": "long" | "short" | "both",
 "entry_long":  {"mode": "all" | "any", "conditions": [condition, ...]},   use [] if unused
 "entry_short": {...}, "exit_long": {...}, "exit_short": {...},          exits are optional ([] = none)
 "stop":   {"type": "atr" | "percent" | "swing", "value": number, "period": integer},
 "target": {"type": "r" | "atr" | "percent" | "none", "value": number, "period": integer},
 "trail":  {"type": "none" | "atr" | "breakeven", "value": number, "period": integer},
 "max_bars": integer (0 = no time exit), "risk_pct": number (0.25 to 2)}
condition: {"left": operand, "op": ">" | "<" | ">=" | "<=" | "crosses_above" | "crosses_below", "right": operand}
operand (give every field; unused ones may be 0 / "" / []):
  {"type": "price", "field": "open|high|low|close|hl2|hlc3|volume|hour|weekday", "id": "", "params": [], "line": 0, "shift": 0, "value": 0}
  hour = the bar's opening hour in UTC (0-23), weekday = 0 Monday .. 6 Sunday: use them for session or weekend effects,
  e.g. {"left": hour, "op": ">=", "right": value 13} and {"left": hour, "op": "<", "right": value 21} for the US session.
  {"type": "indicator", "field": "close", "id": "<indicator id>", "params": [..], "line": <output line>, "shift": 0, "value": 0}
  {"type": "value", "field": "close", "id": "", "params": [], "line": 0, "shift": 0, "value": 30}
"shift": 1 = the previous bar. Signals are read on closed bars; orders fill at the next bar's open.
stop atr: value x ATR(period) from entry. stop percent: value % from entry.
stop swing: beyond the lowest low (long) / highest high (short) of the last `period` bars, plus value % buffer.
target r: value x the stop distance.
"trail": {"type": "none" | "atr" | "breakeven", "value": number, "period": integer}: atr pulls the stop to
value x ATR(period) behind each close; breakeven moves it to the entry after value R of profit.
Fees 0.055% per side, slippage (more on volatile bars) and the real funding payments are charged.
Tip: the previous N-bar high/low is indicator dc with params [N], line 0 / 2, shift 1.
Tip: supertrend line 2 is the trend direction (+1 up, -1 down).)";

std::string statsLine(const Stats& s) {
    std::ostringstream o;
    o << s.trades << " trades, win " << fmt(s.winRate, 0) << "%, net " << (s.netPct >= 0 ? "+" : "") << fmt(s.netPct, 1)
      << "%, max drawdown " << fmt(s.maxDrawdownPct, 1) << "%, t=" << fmt(s.tStat, 2);
    return o.str();
}

}  // namespace

std::string strategyFormatDoc() { return kFormatDoc; }

std::string labSystemPrompt() {
    return "You are a quantitative trading researcher working with a backtesting engine. You design simple, "
           "robust, rule-based strategies for ONE market and timeframe, written in the engine's JSON format. The "
           "engine chooses strategies on a development period (first 80%) and only trusts one that is profitable "
           "in most of its sub-periods, beats a luck bar measured on shuffled prices, still works with nudged "
           "settings, and finally makes money on an untouched holdout (last 20%). Avoid curve fitting: use few conditions, standard indicator "
           "settings and stops that give the trade room. Each strategy should take enough trades to mean "
           "something (at least 20 in the development period). Make the strategies genuinely different ideas, "
           "not small tweaks of each other, unless you are asked to refine. Only use indicator ids and lines from "
           "the reference list. Write the notes for a learner: plain words, short sentences.";
}

std::string marketProfile(const std::vector<Candle>& c, size_t devEnd, const Timeframe& tf,
                          const std::vector<std::pair<double, double>>& funding) {
    devEnd = std::min(devEnd, c.size());
    std::ostringstream o;
    if (devEnd < 50) return "not enough data\n";
    std::vector<double> r;
    for (size_t i = 1; i < devEnd; ++i)
        if (c[i - 1].c > 0 && c[i].c > 0) r.push_back(std::log(c[i].c / c[i - 1].c));
    const double n = static_cast<double>(r.size());
    double mean = 0, var = 0, absMean = 0;
    for (double x : r) {
        mean += x;
        absMean += std::fabs(x);
    }
    mean /= n;
    absMean /= n;
    for (double x : r) var += (x - mean) * (x - mean);
    var /= n;
    double ac = 0;
    for (size_t i = 1; i < r.size(); ++i) ac += (r[i] - mean) * (r[i - 1] - mean);
    ac = var > 0 ? ac / (n * var) : 0;
    const size_t q = 8;
    double vq = 0;
    size_t cnt = 0;
    for (size_t i = q; i <= r.size(); ++i) {
        double s = 0;
        for (size_t k = i - q; k < i; ++k) s += r[k] - mean;
        vq += s * s;
        ++cnt;
    }
    double vr = cnt && var > 0 ? vq / cnt / (q * var) : 1;
    double ema = c[0].c, alpha = 2.0 / 201.0, range = 0;
    int above = 0, counted = 0;
    for (size_t i = 0; i < devEnd; ++i) {
        ema += alpha * (c[i].c - ema);
        if (i >= 200) {
            above += c[i].c > ema ? 1 : 0;
            ++counted;
        }
        if (c[i].c > 0) range += (c[i].h - c[i].l) / c[i].c;
    }
    o << "Average bar range " << fmt(range / devEnd * 100, 2) << "%, average absolute bar return " << fmt(absMean * 100, 3)
      << "%.\n";
    o << "Lag-1 autocorrelation of bar returns " << fmt(ac, 3) << " (negative = moves tend to reverse, positive = they "
      << "continue). Variance ratio over 8 bars " << fmt(vr, 2) << " (below 1 = mean reverting, above 1 = trending).\n";
    if (counted > 0)
        o << "Close above its EMA 200 on " << fmt(100.0 * above / counted, 0) << "% of bars. Buy and hold over the "
          << "development part " << fmt(buyAndHoldPct(c, 0, devEnd - 1), 1) << "%.\n";
    // Calendar effects (noisy: a t below 2 is weak evidence).
    auto buckets = [&](int count, auto keyOf, auto label) {
        std::vector<double> sum(static_cast<size_t>(count), 0), sq(static_cast<size_t>(count), 0);
        std::vector<int> num(static_cast<size_t>(count), 0);
        for (size_t i = 1; i < devEnd; ++i) {
            if (c[i - 1].c <= 0 || c[i].c <= 0) continue;
            double x = std::log(c[i].c / c[i - 1].c) * 100;
            size_t k = static_cast<size_t>(keyOf(c[i].t));
            sum[k] += x;
            sq[k] += x * x;
            ++num[k];
        }
        std::string line;
        for (int k = 0; k < count; ++k) {
            size_t u = static_cast<size_t>(k);
            if (num[u] < 10) continue;
            double m = sum[u] / num[u];
            double sd = std::sqrt(std::max(0.0, sq[u] / num[u] - m * m));
            double t = sd > 0 ? m / sd * std::sqrt(static_cast<double>(num[u])) : 0;
            line += std::string(line.empty() ? "" : ", ") + label(k) + " " + (m >= 0 ? "+" : "") + fmt(m, 3) + "% (t " + fmt(t, 1) + ")";
        }
        return line;
    };
    if (tf.seconds <= 4 * 3600) {
        o << "Average return of bars opening at each UTC hour: "
          << buckets(24, [](double t) { return static_cast<int>(std::fmod(t, 86400.0) / 3600.0); },
                     [](int h) { return std::string(h < 10 ? "0" : "") + std::to_string(h) + "h"; })
          << ".\n";
    }
    static const char* days[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    if (tf.seconds <= 86400)
        o << "Average bar return by weekday: "
          << buckets(7, [](double t) { return static_cast<int>((static_cast<long long>(std::floor(t / 86400.0)) + 3) % 7); },
                     [&](int d) { return std::string(days[d]); })
          << ".\n";
    double fsum = 0;
    int fn = 0, fpos = 0;
    for (const auto& f : funding)
        if (f.first >= c[0].t && f.first < c[devEnd - 1].t) {
            fsum += f.second;
            ++fn;
            fpos += f.second > 0 ? 1 : 0;
        }
    if (fn > 0)
        o << "Funding: average " << fmt(fsum / fn * 100, 4) << "% per settlement, positive " << fmt(100.0 * fpos / fn, 0)
          << "% of the time (positive = longs pay shorts).\n";
    return o.str();
}

std::string devSummary(const Result& r, const Config& cfg) {
    std::ostringstream o;
    o << statsLine(r.train) << ", profitable in " << r.foldsPositive << " of " << r.foldNet.size() << " periods";
    int needFolds = static_cast<int>(std::ceil(0.75 * std::max(1, cfg.folds)));
    if (r.train.trades < cfg.minDevTrades) o << " - too few trades";
    else if (r.train.netPct <= 0) o << " - loses money";
    else if (r.foldsPositive < needFolds) o << " - not steady across periods";
    else if (!r.beatsLuck) o << " - edge below the luck bar " << fmt(r.luckThreshold, 2);
    else if (r.robustShare >= 0 && !r.robust) o << " - fragile: only " << fmt(r.robustShare * 100, 0) << "% of nudged settings profitable";
    else o << " - passes the development checks";
    return o.str();
}

std::string tailorPrompt(const std::string& symbol, const Timeframe& tf, const std::vector<Candle>& c, const Config& cfg,
                         const std::vector<Candidate>& ranked, int ideas, const BarSource& src) {
    std::ostringstream o;
    size_t split = static_cast<size_t>(std::floor(c.size() * (1.0 - cfg.holdoutFrac)));
    o << "## Market: " << symbol << " USDT perpetual on Bybit, " << tf.label << " bars\n";
    o << "Development data: " << split << " bars from " << fmtTime(c.front().t, false) << " to " << fmtTime(c[split - 1].t, false)
      << " UTC. Later data is kept back as a final test and is not shown.\n";
    o << "Bars: " << src.explanation() << "\n\n";
    o << "## How this market behaved in the development data\n" << marketProfile(c, split, tf, cfg.funding) << "\n";
    if (!ranked.empty())
        o << "## Luck bar\nOn shuffled copies of these prices (same moves, random order) the best built-in strategy reaches "
          << "t = " << fmt(ranked.front().result.luckThreshold, 2) << ". A strategy must beat that to count.\n\n";
    o << "## Best built-in strategies on the development data\n";
    size_t shown = 0;
    for (const auto& e : ranked) {
        if (shown++ >= 8) break;
        o << shown << ". " << e.spec.name << ": " << devSummary(e.result, cfg) << "\n   rules: " << toJson(e.spec).dump() << "\n";
    }
    o << "\n## " << kFormatDoc << "\n\n## Indicator reference (id, params in order, output lines)\n" << indicatorReference() << "\n";
    o << "Design " << ideas << " strategies tailored to THIS market's character above (trend or mean reversion, "
      << "volatility, hour/weekday effects, funding). Each must take at least 25 trades in the development data and "
      << "pass: profitable in at least 3 of 4 consecutive periods, a per-trade t-statistic above the luck bar, and "
      << "still profitable when its settings are nudged by about 20%. Prefer few conditions and standard settings; "
      << "costs (0.055% fee per side, slippage, funding) are charged. Explain each idea in one sentence in notes.\n";
    return o.str();
}

std::string labPrompt(const LabRequest& req, const std::vector<Candle>& c, const std::vector<LabEntry>& ranked,
                      const std::vector<LabEntry>& previousAi, int round) {
    std::ostringstream o;
    MarketSnapshot m = req.snapshot;
    m.candles = c;  // context from the same data the engine uses
    o << buildMarketContext(m, 120) << "\n";
    size_t split = static_cast<size_t>(std::floor(c.size() * (1.0 - req.bt.holdoutFrac)));
    o << "## Backtest data\n";
    o << c.size() << " closed " << req.tf.label << " bars from " << fmtTime(c.front().t, false) << " to "
      << fmtTime(c.back().t, false) << " UTC. Development part ends at " << fmtTime(c[split].t, false)
      << " UTC; the rest is the holdout, which you are not shown.\n";
    o << "Bars: " << req.source.explanation() << "\n";
    o << "Buy and hold over the development part: " << fmt(buyAndHoldPct(c, 0, split), 1) << "%.\n";
    o << "\n## How this market behaved in the development data\n" << marketProfile(c, split, req.tf, req.bt.funding) << "\n";
    if (!ranked.empty())
        o << "Luck bar: shuffled prices reach a t-statistic of " << fmt(ranked.front().result.luckThreshold, 2)
          << "; a real edge must beat it.\n\n";
    o << "## " << kFormatDoc << "\n\n## Indicator reference (id, params in order, output lines)\n"
      << indicatorReference() << "\n";
    o << "## Best strategies so far (backtested on this data)\n";
    size_t shown = 0;
    for (const auto& e : ranked) {
        if (shown++ >= 10) break;
        o << shown << ". " << e.spec.name << (e.round > 0 ? " [your earlier idea]" : " [built-in]") << "\n";
        o << "   development: " << devSummary(e.result, req.bt) << "\n";
        o << "   rules: " << toJson(e.spec).dump() << "\n";
    }
    if (round > 1 && !previousAi.empty()) {
        o << "\n## How your previous ideas did\n";
        for (const auto& e : previousAi)
            o << "- " << e.spec.name << ": development " << devSummary(e.result, req.bt) << "\n";
    }
    if (!trim(req.idea).empty()) o << "\n## What the user wants\n" << req.idea << "\n";
    if (round <= 1) {
        o << "\nPropose 4 new strategies for " << req.symbol << " " << req.tf.label
          << " tailored to how this market behaves (see above) that you expect to pass the checks: profitable across "
             "the development periods, above the luck bar, and robust to small changes of their settings. Explain "
             "briefly in notes why each fits this market.\n";
    } else {
        o << "\nPropose up to 3 refined strategies that improve on the best results above (change one thing at a "
             "time and keep what worked). Explain in notes what you changed and why.\n";
    }
    return o.str();
}

std::string ideaToRulesSystemPrompt() {
    return "You translate trading strategies written in words into the exact rule format of a backtesting engine, "
           "so the same strategy can be backtested and then traded automatically. Stay faithful to the idea: the "
           "same direction(s), entry and exit logic, stop and target. Where the format cannot express a rule "
           "exactly, use the closest conditions it can express and say so plainly in notes. Only use indicator ids "
           "and lines from the reference list. Never invent conditions the strategy does not have.";
}

std::string ideaToRulesPrompt(const std::string& idea, const std::string& symbol, const Timeframe& tf) {
    std::ostringstream o;
    o << "## The strategy (" << symbol << " USDT perpetual on Bybit, " << tf.label << " bars)\n" << idea << "\n\n";
    o << "## " << kFormatDoc << "\n\n## Indicator reference (id, params in order, output lines)\n" << indicatorReference() << "\n";
    o << "Write exactly ONE strategy in the format above that trades this idea on " << symbol << " " << tf.label
      << " bars, in \"strategies\" (a list with one item). Signals are read on closed bars and orders go in at the "
         "next bar's open. Keep its name short. In notes, list in plain words anything you had to approximate or "
         "leave out (for example price levels that only held at one moment, or discretionary judgement).\n";
    return o.str();
}

StrategyTest testStrategy(const std::string& marketRest, const std::string& symbol, const Timeframe& tf, int bars,
                          const Spec& spec, Config cfg, const std::atomic<bool>* cancel,
                          const std::function<void(const std::string&)>& status) {
    StrategyTest out;
    auto say = [&](const std::string& s) {
        if (status) status(s);
    };
    auto cancelled = [&] { return cancel && cancel->load(); };
    say("downloading " + std::to_string(bars) + " " + tf.label + " bars of " + symbol + "...");
    std::string err;
    auto candles = fetchHistory(marketRest, Category::Linear, symbol, tf, bars + 1, cancel, &err);
    if (cancelled()) {
        out.error = "cancelled";
        return out;
    }
    if (static_cast<int>(candles.size()) > bars) candles.erase(candles.begin(), candles.end() - bars);
    if (candles.size() < 300) {
        out.error = "Not enough history for " + symbol + " " + tf.label + " (" + std::to_string(candles.size()) + " bars)" +
                    (err.empty() ? "" : ": " + err);
        return out;
    }
    if (static_cast<int>(candles.size()) < bars - 1)
        out.warnings.push_back("Only " + std::to_string(candles.size()) + " bars of history exist for this market.");
    bybit::Rest rest(marketRest);
    std::string ierr;
    for (const auto& ins : rest.instruments(Category::Linear, &ierr))
        if (ins.symbol == symbol) out.ins = ins;
    if (out.ins.symbol.empty()) {
        out.error = symbol + " is not a tradable USDT perpetual on Bybit" + (ierr.empty() ? "" : " (" + ierr + ")");
        return out;
    }
    say("downloading funding history...");
    std::string ferr;
    cfg.funding = rest.fundingHistory(symbol, static_cast<int64_t>(candles.front().t * 1000),
                                      static_cast<int64_t>(candles.back().t * 1000) + 3600000, &ferr);
    out.fundingIncluded = !cfg.funding.empty();
    if (!out.fundingIncluded) out.warnings.push_back("funding history unavailable" + (ferr.empty() ? "" : ": " + ferr));
    std::string terr;
    for (const auto& t : rest.tickers(Category::Linear, &terr))
        if (t.symbol == symbol && t.turnover24h > 0 && t.turnover24h < 100e6) cfg.slippagePct = std::max(cfg.slippagePct, 0.05);
    if (cancelled()) {
        out.error = "cancelled";
        return out;
    }
    say("backtesting \"" + spec.name + "\" with fees, slippage and funding...");
    Evaluator ev(candles);
    std::vector<LabEntry> v{LabEntry{spec, run(spec, ev, cfg), 1}};
    say("measuring the luck bar on shuffled prices...");
    out.luckThreshold = luckThreshold(candles, libraryStrategies(), cfg, 5, 1234, {});
    if (cancelled()) {
        out.error = "cancelled";
        return out;
    }
    say("checking nudged settings and the holdout...");
    rankCandidates(v, ev, cfg, out.luckThreshold, 1);
    out.entry = v.front();
    out.candles = std::move(candles);
    return out;
}

void Lab::runJob(LabRequest req) {
    LabResult out;
    out.symbol = req.symbol;
    out.timeframe = req.tf.label;
    out.category = req.category;

    // 1) History.
    std::vector<Candle> candles;
    if (static_cast<int>(req.candles.size()) >= req.bars) {
        candles.assign(req.candles.end() - req.bars, req.candles.end());
    } else {
        setStatus("downloading " + std::to_string(req.bars) + " " + req.tf.label + " bars of " + req.symbol + "...", 0.02f);
        std::string err;
        candles = fetchHistory(req.marketRest, req.category, req.symbol, req.tf, req.bars + 1, &cancel_, &err);
        if (static_cast<int>(candles.size()) > req.bars) candles.erase(candles.begin(), candles.end() - req.bars);
        if (candles.size() < 300) {
            out.error = "Not enough history for " + req.symbol + " " + req.tf.label + " (" +
                        std::to_string(candles.size()) + " bars)" + (err.empty() ? "" : ": " + err);
            std::lock_guard lock(mu_);
            result_ = std::move(out);
            return;
        }
        if (static_cast<int>(candles.size()) < req.bars - 1)
            out.warnings.push_back("Only " + std::to_string(candles.size()) + " bars of history exist for this market.");
    }
    if (cancel_) return;
    // Real funding payments for perpetuals; thinly traded markets get more slippage.
    if (req.category == Category::Linear) {
        setStatus("downloading funding history...", 0.06f);
        std::string ferr;
        bybit::Rest rest(req.marketRest);
        req.bt.funding = rest.fundingHistory(req.symbol, static_cast<int64_t>(candles.front().t * 1000),
                                             static_cast<int64_t>(candles.back().t * 1000) + 3600000, &ferr);
        out.fundingIncluded = !req.bt.funding.empty();
        if (!out.fundingIncluded) out.warnings.push_back("funding history unavailable" + (ferr.empty() ? "" : ": " + ferr));
    }
    if (req.snapshot.ticker.turnover24h > 0 && req.snapshot.ticker.turnover24h < 100e6) req.bt.slippagePct = 0.05;
    size_t split = static_cast<size_t>(std::floor(candles.size() * (1.0 - req.bt.holdoutFrac)));
    out.buyHoldPct = buyAndHoldPct(candles, 0, candles.size() - 1);
    out.buyHoldTrainPct = buyAndHoldPct(candles, 0, split);
    out.buyHoldTestPct = buyAndHoldPct(candles, split, candles.size() - 1);

    // 2) Built-in library, reading signals on the chart's bars (candles,
    //    Heikin-Ashi, Renko, volume or pulse candles) and filling orders on the real candles.
    if (req.source.kind == BarSource::Kind::Renko && req.source.renkoBox <= 0) {
        // No box given (terminal): the chart's default, ATR(14) of the history on the tick grid.
        double box = ind::renkoAtrBox(candles, 14);
        if (req.snapshot.ins.tickSize > 0) box = std::max(req.snapshot.ins.tickSize, roundToStep(box, req.snapshot.ins.tickSize));
        req.source.renkoBox = std::max(box, candles.back().c * 0.0002);
    }
    if (req.source.kind == BarSource::Kind::Volume && req.source.barVolume <= 0) {
        // No volume given (terminal): the chart's default, the average candle volume of the history.
        req.source.barVolume = ind::averageCandleVolume(candles);
        if (!(req.source.barVolume > 0)) {
            out.error = "This market reports no volume, so there are no volume candles to backtest.";
            std::lock_guard lock(mu_);
            result_ = std::move(out);
            return;
        }
    }
    if (req.source.kind == BarSource::Kind::Pulse && req.source.pulseUnit <= 0) {
        // No unit given (terminal): the chart's default, 4 average candles of movement.
        req.source.pulseUnit = pulse::unitFor(candles, pulse::kDefaultSize);
        if (!(req.source.pulseUnit > 0)) {
            out.error = "The price did not move in this history, so there are no pulse candles to backtest.";
            std::lock_guard lock(mu_);
            result_ = std::move(out);
            return;
        }
    }
    SignalSeries sig = req.source.plain() ? SignalSeries{} : makeSignalSeries(candles, req.source);
    Evaluator ev = req.source.plain() ? Evaluator(candles) : Evaluator(sig.bars, candles, sig.realIndex);
    out.source = req.source;
    out.signalBars = req.source.plain() ? candles.size() : sig.bars.size();
    if (!req.source.plain() && out.signalBars < 120) {
        out.error = "Only " + std::to_string(out.signalBars) + " " + req.source.label() + " formed in " +
                    std::to_string(candles.size()) + " " + req.tf.label +
                    " bars: too few to judge a strategy. Load more history, or use a smaller " +
                    (req.source.kind == BarSource::Kind::Volume  ? "volume per candle."
                     : req.source.kind == BarSource::Kind::Pulse ? "pulse size."
                                                                  : "Renko box.");
        std::lock_guard lock(mu_);
        result_ = std::move(out);
        return;
    }
    auto lib = libraryStrategies();
    std::vector<LabEntry> entries;
    for (size_t i = 0; i < lib.size(); ++i) {
        if (cancel_) return;
        setStatus("backtesting built-in strategy " + std::to_string(i + 1) + " of " + std::to_string(lib.size()),
                  0.1f + 0.2f * static_cast<float>(i) / lib.size());
        entries.push_back({lib[i], run(lib[i], ev, req.bt), 0});
    }
    out.libraryCount = static_cast<int>(lib.size());
    setStatus("measuring the luck bar on shuffled prices...", 0.32f);
    out.luckThreshold = luckThreshold(candles, lib, req.bt, 5, 1234, req.source);
    if (cancel_) return;
    setStatus("checking the best strategies with nudged settings...", 0.38f);
    rankCandidates(entries, ev, req.bt, out.luckThreshold);

    // 3) AI rounds.
    std::vector<std::string> ids;
    for (const auto& d : ind::registry()) ids.push_back(d.id);
    std::vector<LabEntry> lastAi;
    for (int round = 1; round <= req.aiRounds; ++round) {
        if (cancel_) return;
        float p0 = 0.4f + 0.55f * static_cast<float>(round - 1) / req.aiRounds;
        setStatus("asking " + req.aiName + " for strategies (round " + std::to_string(round) + " of " +
                      std::to_string(req.aiRounds) + ")... this can take a few minutes",
                  p0);
        ClaudeRequest ai = req.ai;
        ai.systemPrompt = labSystemPrompt();
        ai.jsonSchema = proposalSchema(ids);
        ai.prompt = labPrompt(req, candles, entries, lastAi, round);
        ai.timeoutSec = std::max(ai.timeoutSec, 420);
        ClaudeResult res = runAi(ai, &cancel_);
        out.aiCost += res.costUsd;
        out.aiTokens += res.inputTokens + res.outputTokens;
        if (cancel_) return;
        if (!res.ok) {
            out.warnings.push_back(req.aiName + " round " + std::to_string(round) + " failed: " + res.error);
            break;
        }
        std::string notes = res.structured.value("notes", std::string());
        if (!notes.empty()) out.aiNotes += (out.aiNotes.empty() ? "" : "\n\n") + notes;
        lastAi.clear();
        int n = 0;
        for (const auto& sj : res.structured.value("strategies", json::array())) {
            std::string err;
            auto spec = parseSpec(sj, &err);
            if (!spec) {
                out.warnings.push_back(req.aiName + " proposal skipped: " + err);
                continue;
            }
            if (!err.empty()) out.warnings.push_back(spec->name + ": " + err);
            spec->source = req.aiName;
            setStatus("backtesting " + req.aiName + "'s idea: " + spec->name, p0 + 0.4f / req.aiRounds);
            LabEntry e{*spec, run(*spec, ev, req.bt), round};
            lastAi.push_back(e);
            entries.push_back(e);
            ++n;
        }
        out.aiCount += n;
        if (n == 0) out.warnings.push_back(req.aiName + " round " + std::to_string(round) + " gave no usable strategy");
        rankCandidates(entries, ev, req.bt, out.luckThreshold);
        for (auto& e : lastAi)  // report the AI's ideas with their checked results
            for (const auto& x : entries)
                if (x.round == e.round && x.spec.name == e.spec.name) e = x;
    }

    setStatus("done", 1.0f);
    out.candles = std::move(candles);
    out.entries = std::move(entries);
    out.finishedAt = nowSeconds();
    std::lock_guard lock(mu_);
    result_ = std::move(out);
}

}  // namespace cw::bt
