// Echo: the echobot 2.0.1 strategy, an 8-coin trend book on USDT perpetuals that is
// rebalanced once a day after the 00:00 UTC close. This is a line-by-line port of
// echobot/bot/strategy.py (and the order rules of echobot/bot/trader.py), so the
// app trades what echobot's backtest measured; tests check it against the Python.
//
// Each day, on closed daily bars (the last 300):
//   1. Universe: perpetuals with 60 days of history and a 30-day median quote
//      volume of at least $20M.
//   2. Trend strength per coin: the mean over L = 7, 14, 28, 56 days of
//      tanh(2.5 * return_L / (daily vol 30 * sqrt(L))). Long when positive, short
//      when negative.
//   3. Size: strength x inverse volatility (mean of 1/vol over 10, 15, 20, 30 days),
//      scaled to gross 1, smoothed with EMAs of 3, 5 and 8 days.
//   4. The 8 largest by size are kept, rescaled back to the gross before the cut.
//   5. Volatility target: the book is scaled so its own trailing 30-day volatility
//      would be 80% a year (scale at most 6x, gross at most 3x equity).
// Coins whose smallest order is above 10% of the money traded are left out on every
// day (so the next-best coins are held), as echobot does on small accounts.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::echo {

struct Params {
    std::vector<int> lookbacks = {7, 14, 28, 56};  // trend horizons, days
    double k = 2.5;                                // tanh steepness of the strength signal
    int strengthVol = 30;                          // vol window that normalizes each return
    std::vector<int> invVolWindows = {10, 15, 20, 30};
    std::vector<int> spans = {3, 5, 8};            // EMA smoothing of the weights, days
    int topN = 8;                                  // positions kept
    double targetVol = 0.80;                       // yearly volatility the book aims at
    int volLookback = 30;                          // realized-vol window for the target
    double maxScale = 6.0;                         // cap on the vol-target multiplier
    double maxGross = 3.0;                         // cap on sum(|w|), x equity
    double costBps = 7.0;                          // cost per side in the book's own P&L
    int minHistory = 60;                           // days of history before a coin trades
    double minDollarVol = 20e6;                    // 30-day median quote volume floor (USD)
    int liqLookback = 30;
};

// Daily bars of many coins on one calendar: rows are days (ascending), columns coins
// (sorted by name, as echobot orders them). NaN where a coin has no bar that day.
struct Panel {
    std::vector<double> days;                 // bar open time, unix seconds (00:00 UTC)
    std::vector<std::string> coins;           // base names, e.g. "BTC"
    std::vector<std::vector<double>> close;   // [coin][day]
    std::vector<std::vector<double>> qvol;    // [coin][day], quote volume (USDT)
    size_t rows() const { return days.size(); }
};

// Builds a panel from each coin's closed daily candles (any order, any lengths).
Panel makePanel(const std::map<std::string, std::vector<Candle>>& bars);

struct Book {
    std::vector<double> weights;  // last day's target weights per coin (signed, x equity)
    std::vector<bool> eligible;   // last day
    double scale = 0;             // vol-target multiplier on the last day
    int eligibleCount = 0;
};

// strategy.target_weights. `exclude`: coins never held (treated as absent, as echobot
// drops their columns). `all`, when given, receives every day's weights [day][coin].
Book targetWeights(const Panel& p, const Params& prm, const std::set<std::string>& exclude = {},
                   std::vector<std::vector<double>>* all = nullptr);

// Tokenized stocks, metals and FX that echobot keeps out of its crypto universe.
bool excludedName(const std::string& base);
// A USDT perpetual echobot would trade: quote USDT, trading, a perpetual, crypto.
bool inUniverse(const Instrument& ins);

// The smallest order the exchange accepts, in USDT (signals.min_trade_usdt).
double minTradeUsdt(const Instrument& ins, double price);

// What echobot holds for an account (signals.compute_targets after the download).
struct Targets {
    std::map<std::string, double> weights;  // symbol -> signed fraction of the money traded
    std::string asof;                       // the daily close they were computed on, "2026-12-11"
    double asofTime = 0;                    // its bar's open time (unix seconds)
    int universe = 0, eligible = 0, longs = 0, shorts = 0;
    double gross = 0, net = 0, scale = 0;
    std::vector<std::string> skipped;       // coins left out (too coarse, or held by someone else)
    std::string error;                      // why there are no targets
    std::map<std::string, double> vol;      // symbol -> daily volatility (the Flow strategy; its short guard needs it)
    std::string note;                       // on the data they were worked out from, for the log and the screen
};

// `symbols`: base -> exchange symbol. `skip`: coins left out on every day.
// `leverage`: multiplier on the weights (echobot's LEVERAGE, 1), capped at maxGross.
Targets computeTargets(const Panel& p, const std::map<std::string, std::string>& symbols, const Params& prm,
                       const std::set<std::string>& skip, double leverage = 1.0);

// One order of a rebalance (trader.reconcile).
struct PlannedOrder {
    std::string symbol;
    bool buy = true;
    double qty = 0;
    bool reduceOnly = false;
    double notional = 0;
    std::string reason;  // "open", "close", "trim" or "adjust"; "fill up": flow::fillSides
};

// The orders that move `positions` (symbol -> signed qty) to `weights` x `equity`:
// a change is skipped when it is under max(minOrder, the symbol's minimum) or, for a
// position kept on the same coin, under `band` of its target; closes and new positions
// always trade (new ones above the minimum). Quantities are rounded down to the step.
std::vector<PlannedOrder> reconcile(const std::map<std::string, double>& weights, double equity,
                                    const std::map<std::string, double>& positions,
                                    const std::map<std::string, double>& prices,
                                    const std::map<std::string, Instrument>& instruments, double minOrder, double band);

// What echobot's replay measured, for the screens (Binance USDT perpetuals, 7 bps a
// side, real funding; choices made on 2020-04..2024, 2025-26 held out).
struct Measured {
    double yearlyPct = 181, sharpe = 1.60, maxDrawdownPct = -54;
    double heldOutYearlyPct = 124, heldOutSharpe = 1.35;
    double worstDayPct = -63;  // 13 Mar 2020
    // A $200 account since 2022: dollars a day at first, how often $2 or more was made.
    double usd200PerDay = 0.63, usd200WorstDay = -49, usd200WorstMonth = -75, usd200AfterYear = 337;
    int usd200DaysOver2Pct = 38, usd200MonthsOver2Pct = 54;
};
inline constexpr Measured kMeasured{};

}  // namespace cw::echo
