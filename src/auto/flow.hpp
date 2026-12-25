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

inline constexpr int kPath = 92;      // days of its past weights it hands to the learned engines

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

// A small account cannot place its smallest positions. On each side, what those add up to goes to the largest of
// them instead, one smallest order each: from a quarter of that order on, and within the caps, but for a short,
// which may be a tenth of the account when that is what one order takes: otherwise an account under 100 USDT
// could sell no coin short, and would be left with the longs alone (strategy/PROTOCOL13.md). The rest are dropped.
// `even`, for the learned engine's book of hundreds of coins (strategy/rounds/z63.py): when that leaves one side
// short of its share (an account of 50 USDT can sell nothing short, one of 100 has no hedge in BTC and ETH), it gets
// more smallest orders, from a twentieth of one on, and after that the smallest positions of the other side go, so
// that long and short differ by what the strategy wants. The daily book alone gains nothing by it.
inline constexpr double kSmallFrom = 0.25, kSmallShort = 0.10, kSmallEven = 0.05;
void fitSmallOrders(echo::Targets& t, double money, const std::map<std::string, double>& prices,
                    const std::map<std::string, Instrument>& instruments, const Params& prm, bool even = false);
// The smallest order Bybit takes, in USDT: whole steps, with a little room for the price to move.
double smallestOrder(const Instrument& ins, double price);

// A small account changes a position it holds only once a whole smallest order is missing, so for most of the time each
// side holds less than the strategy wants of it. This adds to the `orders` of a rebalance: on each side the coins it
// holds already grow by one smallest order each, those that miss the most of one first and only where at least half of
// one is missing, until less than half an order of the side's share is missing (strategy/rounds/d1.py, PROTOCOL19.md).
// `positions`: symbol -> signed coins, before those orders. It is for the levels from Max on, where a small account
// misses the most, and for up to kFillUpTo USDT: with more it makes no difference.
inline constexpr double kFillFrom = 0.5, kFillUpTo = 500;
void fillSides(std::vector<echo::PlannedOrder>& orders, const std::map<std::string, double>& weights, double money,
               const std::map<std::string, double>& positions, const std::map<std::string, double>& prices,
               const std::map<std::string, Instrument>& instruments);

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

}  // namespace cw::flow
