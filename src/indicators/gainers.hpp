// The Gainers radar: the chance that a USDT perpetual makes the day's gainers list
// (+10% or more within the next 24 hours), and the chance of the mirror move
// (-10% or worse), read from its own 1h bars.
//
// Where it comes from: every Binance USDT-M perpetual since 2020, delisted ones
// included (935 symbols; TradFi left out), at every 4-hour close where the
// market had been listed 30 days and traded 2M USDT or more in 24 hours. What
// came before the +10% days:
//   * hourly swings about 40% bigger than a typical market's (1.5% vs 1.05%),
//     and growing: the last 7 days swing more than the last 30;
//   * volume waking up: the last 24 hours at its 30-day normal or above, while
//     a typical moment runs at three quarters of it;
//   * younger, busier markets;
//   * a small run-up and a place near the top of the week's range (weak).
// The radar adds 16 such inputs (moves in units of the market's own swings,
// volume against its own normal, swings against their own past, place in the
// 7- and 30-day range, swing size, turnover), each cut into ten bins, in a
// logistic model fitted on 2020-2023 and checked on 2024-2026, which it never
// saw. On those years its chances held: when it said 10-20% the move came
// 12.3% of the time, 20-30% came 18.9%, against 4.6% for any market.
//
// What it cannot do: tell up from down. The same pattern comes before the
// -10% days about as often (its "down" chance is as high as its "up" chance on
// the same markets). It finds the markets about to move a lot. Measured as a
// trade (buy at the close when the up chance is 15% or more, stop 0.75 typical
// day moves below, trailing stop 1 day move below the best price since, out
// after 24 hours, 0.2% costs): +0.33% a trade on 2020-2023, +0.18% on
// 2024-2026; 38-40% of trades won; the median trade lost 2.6%. The profit came
// from the few big runs: without the best 1% of trades it lost slightly. By
// year: 2020 +0.30%, 2021 +0.60%, 2022 -0.11%, 2023 -0.27%, 2024 +0.69%,
// 2025 +0.20%, 2026 (to November) -0.18%.
#pragma once

#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::gainers {

inline constexpr int kNeedHours = 721;            // closed 1h bars a reading needs (30 days and one)
inline constexpr int kHistoryHours = 800;         // what the trader and the scan download
inline constexpr double kMoveTarget = 0.10;       // a gainer: +10% within 24 hours
inline constexpr double kMinTurnover = 2e6;       // the study's markets traded at least this in 24 hours (USDT)
inline constexpr double kDefaultMinChance = 0.15; // the trader buys at or above this chance
inline constexpr double kStopMoves = 0.75;        // the stop, typical day moves below the entry
inline constexpr double kTrailMoves = 1.0;        // the trailing stop, day moves below the best price since
inline constexpr int kHoldHours = 24;             // out at market after this
inline constexpr double kRestHours = 48;          // no new trade on a market within this of its last one
inline constexpr double kBaseChance = 0.046;      // share of market-days with +10% (2024-2026)

// One of the four parts of the pattern, with how much it adds to the chance of a big move.
struct Part {
    std::string name;  // "volume", "swings", "run", "range"
    double weight = 0; // log-odds it adds against a typical market (both models averaged)
    std::string text;  // "volume 1.8x its 30-day normal"
};

struct Reading {
    bool ok = false;
    std::string error;
    double barTime = 0;   // open time of the hour read
    double price = 0;     // its close
    double up = -1;       // chance of +10% or more within 24 hours, 0-1
    double down = -1;     // chance of -10% or worse within 24 hours, 0-1
    double movePct = 0;   // a typical day's move, % of the price (7 days of hourly swings)
    double turnover24h = 0;
    double inputs[16] = {};
    std::vector<Part> parts;  // most first; only the ones that raise the chance
    std::string pattern;      // the parts in words, or what is missing
};

// Reads hour `at` (default the last) of closed 1h candles, oldest first.
Reading read(const std::vector<Candle>& hourly, int at = -1);

// The chances of a feature vector (in the order of gainers_model.hpp).
double chanceUp(const double* inputs);
double chanceDown(const double* inputs);

// Whole hours from shorter candles (1m to 30m; the bars must divide an hour). An hour
// whose bars are not all there is left out. `ok` is false for bars longer than an hour.
std::vector<Candle> toHourly(const std::vector<Candle>& c, bool* ok = nullptr);

// The chances at every bar of a chart of 1h or shorter bars: each bar gets the reading
// of the last whole hour closed by its own close (NaN while warming up or on longer bars).
struct Series {
    std::vector<double> up, down;
    bool hourly = true;  // false: the bars are longer than an hour, nothing read
};
Series series(const std::vector<Candle>& c);

// "18%", "<1%"
std::string chanceText(double p);

// Price of the stop for a buy at `price` with a typical day move of `movePct`.
double stopFor(double price, double movePct, double stopMoves = kStopMoves);

}  // namespace cw::gainers
