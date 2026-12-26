// Pulse candles: candles on the market's own clock.
//
// A clock candle lasts a fixed time, so quiet nights give rows of meaningless
// dashes and a burst of news is crammed into one giant candle. A pulse candle
// lasts a fixed amount of price MOVEMENT instead: it closes at the end of the
// real candle where the movement since it opened reaches one unit. Quiet
// stretches merge into one candle and busy ones unfold over several, so every
// candle carries about the same weight and shapes compare anywhere on the chart.
//
//  * Movement of a real candle: Parkinson's range estimate of its variance,
//    ln(high / low)^2 / (4 ln 2), plus the squared gap from the previous close.
//    It counts the whole range: a candle that went up and back down moved too.
//  * Unit: `size` times the average movement of one real candle.
//  * Prices are exact: a pulse candle is whole real candles merged, never
//    split: first open, highest high, lowest low, last close, summed volume.
//  * Conviction: ln(close / open) / sqrt(movement inside the candle). About
//    standard normal for a random walk; near +-2 when the movement went one way.
//  * Effort: volume per unit of movement against the median of the previous
//    100 pulse candles (1 = usual): how hard it was to move the price.
//
// Measured on real histories (EURUSD 1h, Google, S&P 500 and Nasdaq daily)
// against ordinary candles merged to the same count: candle sizes vary about
// half as much, moves beyond 3 standard deviations are 4 to 14 times rarer
// (close to what a bell curve gives), and calm and wild stretches no longer
// cluster. Neither conviction nor effort predicts the next candle by itself:
// they describe the candle, they are not signals.
//
// Two builds that start at different candles (a trading window that drops its
// oldest candle each bar) agree again within at most 15 pulse candles on those
// histories, so the recent candles do not depend on where the history starts.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::pulse {

// The chart's default: one pulse candle moves as much as 4 average candles.
constexpr double kDefaultSize = 4;

// Movement of real candle i (log-variance units).
double movement(const std::vector<Candle>& c, size_t i);
// Average movement of one real candle over `c`.
double averageMovement(const std::vector<Candle>& c);
// The movement in one pulse candle: `size` times the average movement.
double unitFor(const std::vector<Candle>& c, double size);
// What a unit means in words: about how far a pulse candle moves, in % of the
// price (100 * sqrt(unit)).
double unitPct(double unit);

struct Info {
    double z = 0;       // conviction (see above)
    double effort = 1;  // volume per movement against the recent median
    double move = 0;    // movement inside the candle, in units
    size_t first = 0, last = 0;  // the real candles it is made of
};

// Pulse candles from real candles. Each candle's `t` is the open time of its
// first real candle. `completedAt[i]`, when given, receives the index of the
// real candle whose close completed candle i. The last, still filling candle
// is only included when `includeForming` (charts; never for signals).
//
// A real candle that moves at least a whole unit always ends a pulse candle,
// so two builds that start at different points line up again after the first
// such candle: trimming old history does not move the recent boundaries.
std::vector<Candle> build(const std::vector<Candle>& c, double unit, std::vector<size_t>* completedAt = nullptr,
                          bool includeForming = false, std::vector<Info>* info = nullptr, size_t maxCandles = 50000);

// Does a pulse candle tend to move the same way as the one before it? Over
// the first `closed` candles, close to close.
struct Character {
    int n = 0;            // pairs counted
    double rate = 0.5;    // share of candles that moved the same way as the one before
    double t = 0;         // (rate - 0.5) / its standard error under a coin flip
    int tendency = 0;     // +1 moves tend to continue, -1 to reverse, 0 no clear tendency
};
Character character(const std::vector<Candle>& pulses, size_t closed);

// The same history as pulse candles and as ordinary candles merged to the
// same count (every `clockPer` candles), side by side.
struct Quality {
    int pulses = 0, clockPer = 1;
    double sizeVarPulse = 0, sizeVarClock = 0;  // coefficient of variation of ln(high / low)
    double extremePulse = 0, extremeClock = 0;  // share of moves beyond 3 standard deviations
    double kurtPulse = 0, kurtClock = 0;        // excess kurtosis of the moves (0 for a bell curve)
};
Quality quality(const std::vector<Candle>& closedReal, double unit);

// Plain words for the charts (desktop and Android say the same things).
std::string characterText(const Character& ch);
std::string qualityText(const Quality& q);       // empty when there is too little history
std::string convictionText(double z);            // "moved one way", "mostly one way", "back and forth"
std::string effortText(double effort);           // "heavy", "usual", "light"
std::string durationText(double seconds);        // "45m", "6h 15m", "3d 4h"

}  // namespace cw::pulse
