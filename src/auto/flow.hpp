// Flow: the daily long/short book of strategy/ (see strategy/README.md), one half of the strategy (the other
// is auto/learned.hpp), on Bybit's own public data: 4-hour candles, turnover and funding. It is a line-by-line port of
// strategy/bybit_search.py and the pandas code it uses; tests check it against the Python.
//
// Each day, on closed days (the last 300), 50 fixed settings each build a book:
//   1. Universe: the 30 to 100 crypto perpetuals with the most turnover (30-day median, at
//      least $10M a day) and 30 to 120 days of history.
//   2. Ranks: funding (paid to hold), its change, momentum, momentum beyond Bitcoin's,
//      distance from the high, low volatility, closes near the high, smooth moves. The top
//      is bought and the bottom sold short, sized by inverse volatility.
//   3. A trend book on the largest coins, at a set share.
//   4. Each part is scaled to a common volatility.
// The 50 books are averaged and scaled to the target volatility: at most 25% of its money
// in a coin, 5% short in a coin other than BTC and ETH, and 3x in all.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "auto/echo.hpp"
#include "core/types.hpp"

namespace cw::flow {

struct Params {
    double targetVol = 0.40;  // yearly volatility the book aims at
    double maxGross = 3.0;    // cap on sum(|w|)
    double maxWeight = 0.25;  // cap on one coin
    double maxShort = 0.05;   // cap on a short in a coin other than BTC and ETH
    double minTurnover = 1e7; // 30-day median turnover floor, USDT a day
};

inline constexpr int kDays = 300;     // days of history it reads
inline constexpr int kMinDays = 200;  // fewer are not enough to size the book

// Rows are days (ascending, no gaps), columns coins. NaN where a coin did not trade.
struct Panel {
    std::vector<double> days;                // 00:00 UTC, unix seconds
    std::vector<std::string> coins;          // bases, sorted; "BTC" and "ETH" must be there
    std::vector<std::vector<double>> close;  // [coin][day]
    std::vector<std::vector<double>> high, low;
    std::vector<std::vector<double>> turnover;
    std::vector<std::vector<double>> rv;     // realised volatility of the day's 4-hour closes
    std::vector<std::vector<double>> fund;   // funding rates stamped in the day, summed
    size_t rows() const { return days.size(); }
};

inline constexpr int kPath = 92;      // days of its past weights it hands to the learned engine

// Today's target weights per coin (signed, x its money). Empty when BTC or ETH is missing.
struct Book {
    std::vector<double> weights;
    std::vector<std::vector<double>> path;  // [day][coin]: those of the last kPath days, today's last
    std::vector<double> vol;  // each coin's daily volatility, NaN when not known
    double scale = 0;
    int eligible = 0;  // coins in the widest universe today
};
Book targetWeights(const Panel& p, const Params& prm);

// A Bybit perpetual it may trade: crypto, quoted in USDT.
bool inUniverse(const Instrument& ins);

// Targets for the orders. `skip`: bases it must not hold (their weight is left in cash).
echo::Targets computeTargets(const Panel& p, const std::map<std::string, std::string>& symbols, const Params& prm,
                             const std::set<std::string>& skip);

// A small account cannot place its smallest positions. On each side, what those add up to goes to the
// largest of them instead, one smallest order each: never more than double a coin's own target nor past
// the caps, and only from 100 USDT on (strategy/small_orders.py). The rest of them are dropped.
void fitSmallOrders(echo::Targets& t, double money, const std::map<std::string, double>& prices,
                    const std::map<std::string, Instrument>& instruments, const Params& prm);
// The smallest order Bybit takes, in USDT: whole steps, with a little room for the price to move.
double smallestOrder(const Instrument& ins, double price);

// One coin's closed days, from 4-hour candles and funding stamps.
struct Days {
    std::map<long, std::vector<double>> rows;  // day number -> close, high, low, turnover, rv, 20:00 close, candles
    std::map<long, double> fund;               // day number -> funding of the day
    long fundFrom = -1, fundTo = -1;           // days the funding is known for; -1: not loaded
};
// Folds closed 4-hour candles into days (`today`: the day number in progress, left out).
void addCandles(Days& d, const std::vector<Candle>& bars, long today);
Panel makePanel(const std::map<std::string, Days>& coins, long today);
// Its turnover ever reached the floor, so its funding matters.
bool everLiquid(const Days& d, double minTurnover, long today);

// What strategy/bybit_final.py and bybit_checks.py measured, for the screens: prices and
// funding of Binance's perpetuals (Bybit's history was not available), Bybit's fee,
// slippage, real funding. Chosen on 2020-07..2024; 2025-01..2026-11 was held out.
// Months are averaged with compounding (strategy/guard_months.py).
struct Measured {
    double monthPct = 5.0, month2026Pct = 3.1, bestMonthPct = 60.8, worstMonthPct = -22.4;
    int months = 23, monthsWon = 16;
    double maxDrawdownPct = -26, worstDayPct = -13.6;
    double tunedMonthPct = 7.7;                           // 2020-07..2024
    double monthPct200 = 4.5, maxDrawdownPct200 = -27;    // a $200 account (strategy/small_orders.py)
    double guardMonthPct = 5.8, guardMonth2026Pct = 5.0, guardBestMonthPct = 63.0, guardWorstMonthPct = -8.4;  // with the short guard
    double guardMaxDrawdownPct = -16, guardWorstDayPct = -7.5;
    int guardMonthsWon = 16;
};
inline constexpr Measured kMeasured{};

}  // namespace cw::flow
