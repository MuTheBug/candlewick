// The Compass chart: LONG, SHORT or NEUTRAL, and what its calls have made.
//
// One reading per bar: the trend over the last 4, 7, 14 and 30 days, each
// measured in noise units (the move over the span divided by the volatility
// known at that bar, times the square root of the span, capped at +-4), and
// averaged. A call starts when the reading passes +0.5 (LONG) or -0.5 (SHORT)
// and ends when it falls back through 0. The chart shows each call with what
// it made, and the call now with its result so far.
//
// Strict: a side only makes calls while it pays. Every candidate call of each
// side is also traded on paper (in at the close it was made, out at the close
// it ended, fees and funding charged). Once a side has at least 5 finished
// paper calls, it is on while their evidence (mean / standard error) is +1 or
// more and off at -1 or less; in between, and before that, it keeps its
// default: LONG on, SHORT off.
//
// Why those defaults and those numbers, measured before it was built on 8
// crypto perpetuals (BTC, ETH, SOL, BNB, XRP, DOGE, ADA, LINK; Binance futures
// 2020-2026; 0.06% fees a side and the real funding):
//  * Over 4 to 30 days, coins that had risen kept rising a little more often
//    than chance; after falls they tended to bounce, so selling them lost.
//  * The rule was fixed on 2020-2023 and then run on 2024-2026, which played no
//    part in choosing it. Started fresh on 2024-2026, following its calls on 1h
//    and 4h bars made about +21% a year on average over the 8 coins, against
//    about +4% for the same rule on the same moves in a random order (real beat
//    98% of those shuffles). Per coin it was mixed: it lost a little on SOL, and
//    on LINK on 4h bars. With its record carried over from 2020-2023, it made
//    money on all 8 in 2024-2026. On 15m bars, 5 coins: +34% a year against +16%
//    shuffled.
//  * The calls won only about a third of the time, with wins about three times
//    the size of losses. Holding the coins outright made more over 2024-2026;
//    the calls earned their keep by sitting out the big falls, with smaller
//    worst drops than holding on 7 of the 8 coins (2022, one of the years the
//    rule was fixed on: -17% against -83% for holding).
//  * Mirror-image SHORT calls lost on crypto in both periods, so they start off.
// Nothing here promises that the next call wins.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::compass {

struct Settings {
    std::array<double, 4> spanDays = {4, 7, 14, 30};  // weekly and longer bars: these many bars
    double enterAt = 0.5;        // the reading that starts a call (noise units)
    double exitAt = 0.0;         // a call ends when the reading falls back through this
    double feePct = 0.06;        // per side, % of the price
    double fundingPct8h = 0.01;  // perpetuals: longs pay, shorts receive, per 8 hours (0 for spot)
    int minCalls = 5;            // finished paper calls of a side before its own record can switch it
    double proveT = 1.0;         // its evidence switches it on at +proveT, off at -proveT
    bool longPrior = true;       // until then: LONG on,
    bool shortPrior = false;     // SHORT off
};

struct Call {
    int side = 0;               // +1 LONG, -1 SHORT
    size_t start = 0;           // made at the close of this bar
    size_t end = 0;             // ended at the close of this bar (the last bar while still open)
    double entry = 0, exit = 0; // closes at start and end
    double pnlPct = 0;          // after fees and funding; so far while open
    bool open = false;
    bool shown = false;         // its side was on when it was made: only these are the chart's calls
};

struct Record {
    int calls = 0, wins = 0;    // finished calls
    double avgPct = 0;          // their average result after costs
    double t = 0;               // evidence: mean / standard error
    double sumPct = 0;          // all of them added up
};

struct Output {
    std::array<int, 4> spanBars{};  // the spans in bars
    size_t warmBars = 0;            // bars before the first reading
    std::vector<float> reading;     // average trend over the spans in noise units (NaN while warming up)
    std::vector<int8_t> call;       // per bar: the call held after its close (+1 LONG, -1 SHORT, 0 NEUTRAL)
    std::vector<Call> calls;        // every candidate call of both sides, in bar order
    Record record;                  // the chart's calls (shown) that finished
    Record longs, shorts;           // every candidate call per side, on paper
    bool longOn = true, shortOn = false;  // what the next call of each side would be
    int now = 0;                    // the call now
    double nowPct = 0;              // its result so far (after costs)
    size_t nowBars = 0;             // bars since it was made
    // Following the calls against holding, from the first reading to the last bar:
    // the % gained, compounded, costs included (holding a perpetual pays funding).
    double followPct = 0, holdPct = 0;
    double followDrop = 0, holdDrop = 0;  // worst fall from a high, % (-100 at most)
    std::string verdict;            // the call now in a few words
    std::string reason;             // why NEUTRAL, or "" while a call is on
};

// `barSeconds` is the timeframe (0: guessed from the bar times). When
// `lastForming`, the last bar is still open: it gets a reading, but no call
// starts or ends on it (it could change before it closes).
Output compute(const std::vector<Candle>& c, double barSeconds = 0, const Settings& s = {}, bool lastForming = false);

// +1 / -1 / 0 per bar: the call held after each bar's close.
std::vector<double> callSeries(const Output& o);

// The same calls on the same bars in a random order, where no trend is real.
struct Luck {
    int runs = 0;
    int calls = 0, wins = 0;    // finished calls over all runs
    double avgPct = 0;          // their average result
    double followPct = 0;       // following them, average per run
};
Luck luckBaseline(const std::vector<Candle>& c, double barSeconds = 0, const Settings& s = {}, int runs = 6,
                  unsigned seed = 2024);

// "LONG", "SHORT" or "NEUTRAL".
const char* callWord(int side);
// "4 days", "9 hours", "25 minutes".
std::string durationText(double seconds);
// The bar length guessed from the bar times (median gap; 3600 if unknown).
double guessBarSeconds(const std::vector<Candle>& c);

}  // namespace cw::compass
