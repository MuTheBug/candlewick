// Backtest engine for bt::Spec strategies.
//
// Rules of the simulation (no look-ahead):
//  * Entry and exit signals are read on the CLOSE of a bar; the order fills
//    at the OPEN of the next bar, with slippage against you.
//  * Stop-loss and take-profit are checked inside every bar after entry,
//    including the entry bar. If one bar touches both, the stop is assumed
//    to have been hit first. A bar that opens past the stop fills at its open.
//  * One position at a time. Size = equity x risk% / stop distance, capped by
//    the leverage limit. Fees are charged on entry and exit.
//  * The data is split in two: the first part ("train") and the last part
//    ("test"). A strategy counts as validated only if it made money in both.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "backtest/spec.hpp"
#include "core/types.hpp"
#include "indicators/indicators.hpp"

namespace cw::bt {

struct Config {
    double startEquity = 10000;
    double feeRate = 0.00055;   // per side (Bybit taker)
    double slippagePct = 0.02;  // % against you on market fills
    double maxLeverage = 5;
    double trainFrac = 0.7;     // share of bars in the training part
};

struct Trade {
    bool isLong = true;
    size_t entryBar = 0, exitBar = 0;
    double entryTime = 0, exitTime = 0;
    double entry = 0, exit = 0, stop = 0, target = 0, qty = 0;
    double pnl = 0;  // after fees
    double r = 0;    // pnl in units of the money risked
    std::string reason;  // "target", "stop", "signal", "time", "end"
};

struct Stats {
    int trades = 0, wins = 0;
    double winRate = 0, netPct = 0, profitFactor = 0, maxDrawdownPct = 0, avgR = 0;
    double score = 0;  // return / drawdown, scaled down when there are few trades
};

struct Result {
    std::vector<Trade> trades;
    std::vector<double> equity;  // marked to market at every bar close
    size_t splitBar = 0;
    Stats all, train, test;
    bool validated = false;
    double rankKey = 0;
};

// Computes and caches indicator lines for one candle series.
class Evaluator {
public:
    explicit Evaluator(const std::vector<Candle>& candles) : c_(candles) {}
    double value(const Operand& o, size_t bar);
    bool check(const Group& g, size_t bar);
    double atr(int period, size_t bar);
    const std::vector<Candle>& candles() const { return c_; }

private:
    const ind::OutLine* line(const std::string& id, const std::vector<double>& params, int line);
    const std::vector<Candle>& c_;
    std::map<std::string, ind::Output> cache_;
};

// Stop and target for a signal on `signalBar` filled at `entryPrice`.
// Returns false if the rules give no valid stop (e.g. the swing low is above
// the entry).
bool tradeLevels(const Spec& s, Evaluator& ev, size_t signalBar, bool isLong, double entryPrice, double* stop,
                 double* target);

Result run(const Spec& s, Evaluator& ev, const Config& cfg);

// Price change over [from, to] in percent (the "just buy and hold" yardstick).
double buyAndHoldPct(const std::vector<Candle>& c, size_t from, size_t to);

}  // namespace cw::bt
