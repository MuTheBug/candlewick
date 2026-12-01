#include "backtest/lab.hpp"

#include <algorithm>
#include <chrono>
#include <thread>
#include <cmath>
#include <sstream>

#include "backtest/library.hpp"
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
  {"type": "price", "field": "open|high|low|close|hl2|hlc3|volume", "id": "", "params": [], "line": 0, "shift": 0, "value": 0}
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
    o << "Buy and hold over the development part: " << fmt(buyAndHoldPct(c, 0, split), 1) << "%.\n";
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
        o << "   development: " << statsLine(e.result.train) << ", profitable in " << e.result.foldsPositive << " of "
          << e.result.foldNet.size() << " periods\n   check: " << e.result.verdict.substr(0, e.result.verdict.find("holdout")) << "\n";
        o << "   rules: " << toJson(e.spec).dump() << "\n";
    }
    if (round > 1 && !previousAi.empty()) {
        o << "\n## How your previous ideas did\n";
        for (const auto& e : previousAi)
            o << "- " << e.spec.name << ": development " << statsLine(e.result.train) << "; "
              << e.result.verdict.substr(0, e.result.verdict.find("holdout")) << "\n";
    }
    if (!trim(req.idea).empty()) o << "\n## What the user wants\n" << req.idea << "\n";
    if (round <= 1) {
        o << "\nPropose 4 new strategies for " << req.symbol << " " << req.tf.label
          << " that you expect to pass the checks: profitable across the development periods, above the luck bar, "
             "and robust to small changes of their settings. Explain briefly in notes why each might work here.\n";
    } else {
        o << "\nPropose up to 3 refined strategies that improve on the best results above (change one thing at a "
             "time and keep what worked). Explain in notes what you changed and why.\n";
    }
    return o.str();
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

    // 2) Built-in library.
    Evaluator ev(candles);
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
    out.luckThreshold = luckThreshold(candles, lib, req.bt, 5, 1234);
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
