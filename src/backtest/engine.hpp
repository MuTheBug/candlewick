// Backtest engine for bt::Spec strategies, and the checks that decide
// whether a backtest result is more than luck.
//
// Simulation (no look-ahead):
//  * Signals are read on the CLOSE of a bar; orders fill at the OPEN of the
//    next bar with slippage against you. Stop-loss fills slip more, in
//    proportion to how volatile the market is.
//  * Stop-loss and take-profit are checked inside every bar after entry; if
//    one bar touches both, the stop counts. A bar that opens past the stop
//    fills at its open. Trailing / break-even stops move after each close.
//  * Fees on entry and exit; funding payments (real Bybit history when
//    given) while a position is open.
//  * One position at a time; size = equity x risk% / stop distance, capped
//    by leverage. With a pyramid rule, units of the same size are added to it
//    on closes that move far enough its way.
//
// Validation (why a strategy is trusted):
//  * The history is split into a development part (first 80%) and a holdout
//    (last 20%). Strategies are chosen using the development part only.
//  * Development: enough trades, profitable overall AND in at least 3 of 4
//    consecutive periods, and a per-trade t-statistic above the "luck bar":
//    the best t-statistic any built-in strategy reaches on shuffled copies of
//    the same prices (same moves, random order, so no real pattern).
//  * Neighbour settings: randomly nudged versions of the strategy (indicator
//    lengths, thresholds, stops) must mostly be profitable too.
//  * Holdout: the chosen strategy must also make money on the untouched last
//    20%. Only then is it "validated".
#pragma once

#include <map>
#include <random>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

#include "backtest/bars.hpp"
#include "backtest/spec.hpp"
#include "core/types.hpp"
#include "indicators/indicators.hpp"

namespace cw::bt {

struct Config {
    double startEquity = 10000;
    double feeRate = 0.00055;    // per side (Bybit taker)
    double slippagePct = 0.02;   // slippage on every market fill, % against you (more on thin markets)
    double volSlippage = 0.02;   // stop-loss fills slip more: extra = this x ATR(14) in % of price
    double maxLeverage = 5;
    double holdoutFrac = 0.2;    // last part of the data, never used to choose
    int folds = 4;               // consecutive periods inside the development part
    int minDevTrades = 20;
    std::vector<std::pair<double, double>> funding;  // (unix time, rate), ascending; empty = no funding
};

struct Trade {
    bool isLong = true;
    size_t entryBar = 0, exitBar = 0;  // real candles
    size_t entrySignalBar = 0;         // signal bar that triggered the entry
    double entryTime = 0, exitTime = 0;
    double entry = 0, exit = 0, stop = 0, initialStop = 0, target = 0, qty = 0;
    double funding = 0;  // funding paid (+) or received (-)
    double pnl = 0;      // after fees and funding
    double r = 0;        // pnl in units of the money risked by the first unit
    double unitRisk = 0; // money the first unit risked at its stop
    int units = 1;       // units held at the end (pyramiding)
    std::string reason;  // "target", "stop", "signal", "time", "end"
};

struct Stats {
    int trades = 0, wins = 0;
    double winRate = 0, netPct = 0, profitFactor = 0, maxDrawdownPct = 0, avgR = 0;
    double tStat = 0;  // mean(R) / sd(R) x sqrt(trades): how unlikely the edge is to be noise
    double score = 0;  // = tStat (kept for display/sorting)
};

struct Result {
    std::vector<Trade> trades;
    std::vector<double> equity;  // marked to market at every bar close
    size_t splitBar = 0;         // first bar of the holdout
    Stats all;
    Stats train;  // development part (first 80%)
    Stats test;   // holdout (last 20%)
    std::vector<double> foldNet;  // net % in each development period
    int foldsPositive = 0;
    double luckThreshold = 0;
    bool beatsLuck = false;
    double robustShare = -1;  // share of nudged variants that were profitable (-1 = not checked)
    double robustMedian = 0;
    bool robust = false;
    bool passesDev = false, holdoutOk = false, validated = false;
    std::string verdict;  // plain-language summary of the checks
    double rankKey = 0;   // development-only ranking
    // For the live watchdog: what the backtest considers normal.
    double maxDrawdownR = 0;
    int maxLossStreak = 0;
};

// Computes and caches indicator lines for the bars a strategy reads. For
// Heikin-Ashi, Renko or volume candles it also knows the real candles behind those bars,
// which is where orders fill.
class Evaluator {
public:
    explicit Evaluator(const std::vector<Candle>& candles) : c_(candles), real_(&candles) {}
    Evaluator(const std::vector<Candle>& signalBars, const std::vector<Candle>& real, const std::vector<size_t>& realIndex)
        : c_(signalBars), real_(&real), map_(&realIndex) {}
    const std::vector<Candle>& real() const { return *real_; }
    bool mapped() const { return map_ != nullptr; }
    // Real candle whose close completed signal bar `i`.
    size_t realIndex(size_t i) const { return map_ ? (*map_)[i] : i; }
    // ATR(14) of the real candles (for stop slippage).
    double realAtr(size_t realBar);
    double value(const Operand& o, size_t bar);
    bool check(const Group& g, size_t bar);
    double atr(int period, size_t bar);
    // The typical day move at a bar as a fraction of the price (the Odds chart's unit), NaN warming up.
    double dayMove(size_t bar);
    // The Odds chart's target for these bars, in day moves (far on 1h bars and longer, near below).
    double oddsTarget();
    const std::vector<Candle>& candles() const { return c_; }
    // Forget operand shortcuts (operands of a finished strategy may be freed).
    void resetShortcuts() { shortcut_.clear(); }

private:
    const ind::OutLine* line(const std::string& id, const std::vector<double>& params, int line);
    const ind::OutLine* lineFor(const Operand& o);
    const std::vector<Candle>& c_;
    const std::vector<Candle>* real_;
    const std::vector<size_t>* map_ = nullptr;
    std::vector<double> realAtr_;
    std::vector<double> dayMove_;
    double oddsTarget_ = -1;
    std::map<std::string, ind::Output> cache_;
    std::unordered_map<const Operand*, const ind::OutLine*> shortcut_;  // per-strategy lookup cache
};

bool tradeLevels(const Spec& s, Evaluator& ev, size_t signalBar, bool isLong, double entryPrice, double* stop,
                 double* target);

// New stop after the close of `bar` for an open trade (trailing / break-even).
// Returns the old stop when nothing moves.
double trailStop(const Spec& s, Evaluator& ev, size_t bar, bool isLong, double entry, double initialStop,
                 double currentStop);

Result run(const Spec& s, Evaluator& ev, const Config& cfg);

// Signal bars completed by the close of real candle `realBar`, as [first, end):
// one for ordinary or Heikin-Ashi candles, none or several Renko bricks, none or
// one volume candle.
std::pair<size_t, size_t> barsCompletedAt(const Evaluator& ev, size_t realBar);

// ---- Validation -------------------------------------------------------------------

struct Candidate {
    Spec spec;
    Result result;
    int round = 0;  // 0 = built-in library, 1.. = AI round
    int tfIndex = -1;  // timeframe it was tested on (scanner; -1 = the only one)
    int series = -1;   // scanner: which timeframe + bar type of the pair
    BarSource source = {};  // bars its signals are read on
};

// Same bars in random order (each bar keeps its own shape and move).
std::vector<Candle> shuffledBars(const std::vector<Candle>& c, unsigned seed);

// Best development t-statistic that any of `lib` reaches on `shuffles`
// shuffled copies of the series: the bar a real edge has to clear.
double luckThreshold(const std::vector<Candle>& c, const std::vector<Spec>& lib, const Config& cfg, int shuffles,
                     unsigned seed, const BarSource& src = {});

// A randomly nudged copy (indicator lengths, thresholds, stops, targets).
Spec perturb(const Spec& s, std::mt19937& rng);

// Backtests `variants` nudged copies and records how many were profitable.
void checkRobustness(const Spec& s, Evaluator& ev, const Config& cfg, Result& r, int variants = 8, unsigned seed = 7);

// Sets the pass/fail flags, the verdict text and the ranking key.
void applyGates(Result& r, const Config& cfg);

// Runs the checks on a set of backtested candidates of one series and sorts
// them best first (development data only decides the order).
void rankCandidates(std::vector<Candidate>& v, Evaluator& ev, const Config& cfg, double luck, int robustTop = 6);

// Correlation of bar returns between two series over the last `lookback`
// bars they share (by time).
double correlation(const std::vector<Candle>& a, const std::vector<Candle>& b, size_t lookback = 1000);

double buyAndHoldPct(const std::vector<Candle>& c, size_t from, size_t to);

}  // namespace cw::bt
