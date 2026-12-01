// Live safety checks for the Auto Trader, kept free of threads and network
// calls so they can be tested on their own.
//
//  * LiveStats / recordTrade: each closed live trade of a pair is compared
//    with what its backtest called normal (longest losing streak, deepest
//    drawdown in R). A pair that clearly does worse is paused: its strategy
//    probably stopped working, or never worked outside the backtest.
//  * drawdownScale: risk for new trades shrinks as the account falls below
//    its high-water mark, and stops at the last level.
//  * ShadowTrade: a rule signal followed on paper bar by bar, whatever the AI
//    decided, so the app can show whether the AI adds or loses money compared
//    with the rules alone.
//  * exitFromFills: the average exit price of a closed position, rebuilt from
//    the account's fills.
#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "backtest/engine.hpp"
#include "trading/broker.hpp"

namespace cw::autotrade {

// What the backtest considers normal for a strategy.
struct Expectation {
    double avgR = 0;
    int maxLossStreak = 0;
    double maxDrawdownR = 0;
};

struct LiveStats {
    int trades = 0, wins = 0, lossStreak = 0;
    double sumR = 0, sumR2 = 0, peakR = 0, drawdownR = 0;
    double meanR() const { return trades ? sumR / trades : 0; }
    double tStat() const;
};

struct PauseCheck {
    bool pause = false;
    std::string reason;
};

// The limits a live record is held to (derived from the backtest).
int streakLimit(const Expectation& e);
double drawdownLimitR(const Expectation& e);

// Adds one closed trade (in R) and says whether the pair should be paused.
PauseCheck recordTrade(LiveStats& s, double r, const Expectation& e);

// Risk multiplier for new trades at a drawdown of `ddPct` from the
// high-water mark: 1, then 0.5 from `half`, 0.25 from `quarter`, 0 from `stop`.
double drawdownScale(double ddPct, double half, double quarter, double stop);

struct ShadowTrade {
    bool isLong = true;
    double entry = 0, stop = 0, initialStop = 0, target = 0;
    double entryBarTime = 0;  // open time of the signal bar
    double lastBarTime = 0;   // last bar already applied
    int bars = 0;             // real candles followed
    int signalBars = 0;       // the strategy's own bars completed since entry (for max_bars)
    double factor = 1;        // AI's size factor (0 = skipped, 1 = full size)
    bool done = false;
    double r = 0;             // result in R (fees included)
    std::string reason;       // how it ended
};

// Moves an open shadow trade through the closed candles it has not seen yet
// (same rules as the backtest: stop first, then target on the real candle,
// then trailing, exit rule and time exit on the strategy's own bars that the
// candle completed). Returns true once it has ended.
bool advanceShadow(ShadowTrade& t, const bt::Spec& s, bt::Evaluator& ev, double feeRate = 0.00055);

// Size-weighted average price of the fills that closed a position opened at
// `since` (seconds). Returns 0 when no closing fill is found.
double exitFromFills(const std::vector<Fill>& fills, const std::string& symbol, bool wasLong, double since);

// R of a closed trade, fees for both sides included.
double tradeR(bool isLong, double entry, double exit, double initialStop, double feeRate = 0.00055);

nlohmann::json toJson(const LiveStats& s);
LiveStats liveStatsFromJson(const nlohmann::json& j);
nlohmann::json toJson(const ShadowTrade& t);
ShadowTrade shadowFromJson(const nlohmann::json& j);

}  // namespace cw::autotrade
