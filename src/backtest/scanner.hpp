// Multi-symbol scanner: finds the pairs worth trading.
//
//   1. Universe: the most liquid USDT perpetuals (24h turnover), or the
//      user's own list. When fewer pairs pass the turnover minimum than were
//      asked for, the minimum is lowered (down to a floor) to reach the count.
//   2. For every pair, on one or several timeframes: backtest every built-in
//      strategy (or only the trend rules, see ScanRules), measure the luck bar
//      on shuffled prices, and rank on the development data. With several
//      timeframes the luck bar is the best result the same multi-timeframe
//      search reaches on shuffled prices, so searching more does not let more
//      luck through. Pairs run in parallel.
//   3. Optionally the AI designs strategies tailored to the most promising
//      pairs from a profile of their development data (it never sees the
//      holdout); they are backtested and ranked with the rest.
//   4. Each pair's single best strategy on the development data is then
//      judged once on the holdout.
//   5. Optionally the AI reviews the validated pairs with the news.
//   6. Pick the best validated pairs that do not move together, and suggest
//      a risk per trade for each (fractional Kelly, capped by the user).
//
// With ScanRules::EveryCoin nothing is picked: the most traded coins of the last
// 30 days are all taken, with one rule and the same risk. Left out are only coins
// listed too recently and those whose smallest order is too big for the balance.
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "ai/claude_cli.hpp"
#include "backtest/lab.hpp"
#include "backtest/scan_rules.hpp"
#include "news/news.hpp"

namespace cw::bt {

struct ScanSettings {
    int tfIndex = 5;                 // 1h
    std::vector<int> tfIndices;      // timeframes to search; empty = only tfIndex
    // Bar types to search on every timeframe: candles, Heikin-Ashi, Renko (box =
    // ATR 14 of the history, like the chart's default), equal-volume candles
    // (each holds the history's average candle volume, like the chart's
    // default). Candles are always included.
    std::vector<BarSource::Kind> barKinds = {BarSource::Kind::Candles};
    // Signal charts whose own calls are searched too, as strategies: the Compass
    // chart's calls, the Tide chart's strong turns, the Proof chart's signals,
    // the Odds chart's calls.
    bool searchCompass = true, searchTide = true, searchProof = true, searchOdds = true;
    // Which strategies are searched (with Trend the signal charts' calls are left out too), or one
    // rule on every coin.
    ScanRules rules = ScanRules::All;
    std::vector<std::string> only;   // search only the strategies with these names (empty = as `rules` says)
    int bars = 4000;                 // per timeframe, fewer if the market is younger
    int minBars = 1200;              // a timeframe with less history is skipped
    int universe = 20;               // how many liquid symbols to test
    double minTurnoverMillions = 50; // 24h turnover filter (USDT)
    double turnoverFloorMillions = 5;  // lowest the filter may go to reach `universe` pairs (0 = never lower it)
    std::vector<std::string> symbols;  // explicit list (overrides the universe filter)
    int picks = 3;                   // pairs to trade
    bool useAi = true;               // AI reviews the validated pairs with the news
    int tailorPairs = 0;             // AI designs strategies for this many of the most promising pairs
    int tailorIdeas = 4;             // strategies per tailored pair
    int threads = 0;                 // 0 = one per CPU core (at most 8)
    bool useNews = true;
    bool cryptoOnly = true;          // skip TradFi perpetuals (gold, stocks, ETFs)
    double maxCorrelation = 0.8;     // do not pick two pairs that move together more than this
    double maxWeekMovePct = 60;      // skip pairs that moved more than this in the last 7 days
    double minHistoryShare = 0.8;    // need this share of `bars` on the first timeframe (skips young coins)
    double kellyFraction = 0.25;     // share of full Kelly used for sizing
    double maxRiskPct = 1.0;         // hard cap on risk per trade (every coin: the risk of each trade)
    double equity = 0;               // every coin: the balance, to leave out coins whose smallest order is too big for it (0 = keep them)
    Config bt;
};

struct PairResult {
    std::string symbol;
    Instrument ins;
    Ticker ticker;
    LabEntry best;                     // best strategy for this pair (chosen on development data)
    int tfIndex = 5;                   // timeframe of the best strategy
    BarSource source;                  // bars its signals are read on (candles, Heikin-Ashi, Renko, volume)
    int seriesTested = 0;              // timeframe x bar type combinations tested
    int timeframesTested = 0;
    bool tailored = false;             // the AI designed strategies for this pair
    int checkedCount = 0;              // strategies that passed the development and luck checks
    double luck = 0;                   // luck bar for this pair
    double weekMovePct = 0;
    std::string skipReason;            // why it cannot be picked (pump, correlation...)
    double buyHoldPct = 0;
    double dayTurnover = 0;            // every coin: its average turnover a day over the last 30 days, USDT
    std::vector<news::Item> news;
    bool aiKeep = true;
    double aiWeight = 1.0;
    std::string aiReason;
    bool picked = false;
    double riskPct = 0;                // suggested risk per trade
    double kellyPct = 0;               // full Kelly from the backtest (with the AI's weight), uncapped up to 100
};

struct ScanResult {
    std::string timeframe;             // e.g. "1h" or "30m-12h"
    int tfIndex = 5;                   // the first timeframe searched
    std::vector<int> tfIndices;
    double turnoverUsedMillions = 0;   // turnover minimum actually used
    std::vector<PairResult> pairs;     // best first
    std::vector<std::string> picks;    // symbols chosen to trade
    bool everyCoin = false;            // the picks are every big coin with one rule (ScanRules::EveryCoin), most traded first
    std::map<std::string, std::map<std::string, double>> correlations;  // between scanned pairs
    std::vector<news::Item> marketNews;
    std::string aiNotes;
    std::vector<std::string> warnings;
    std::string error;
    double aiCost = 0;
    long aiTokens = 0;
    double finishedAt = 0;
    const PairResult* find(const std::string& symbol) const;
};

using Progress = std::function<void(const std::string& status, float fraction)>;

// Blocking scan (use from a worker thread or the terminal mode).
ScanResult runScan(const std::string& marketRest, const ScanSettings& s, const ClaudeRequest& ai,
                   const std::string& aiName, const std::atomic<bool>* cancel, const Progress& progress);

// Risk per trade in % of equity: fraction x Kelly (E[R] / E[R^2]) of the
// backtest trades, capped at `capPct`. 0 when the backtest has no edge.
double kellyRiskPct(const Result& r, double fraction, double capPct);

// Background wrapper for the UI.
class Scanner {
public:
    ~Scanner();
    bool busy() const { return busy_.load(); }
    void start(std::string marketRest, ScanSettings s, ClaudeRequest ai, std::string aiName);
    void cancel() { cancel_ = true; }
    float progress() const { return progress_.load(); }
    std::string status() const;
    std::optional<ScanResult> take();

private:
    std::thread th_;
    std::atomic<bool> busy_{false}, cancel_{false};
    std::atomic<float> progress_{0};
    mutable std::mutex mu_;
    std::string status_;
    std::optional<ScanResult> result_;
};

}  // namespace cw::bt
