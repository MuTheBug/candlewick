// The Tide chart: the trend at every time scale at once, with noise greyed out.
//
// A candle chart gives every wiggle the same weight, and a moving average or
// a trend line looks at one time scale chosen in advance. Tide asks, for every
// bar and every time scale from 2 to 256 bars, one question: was the move over
// that span bigger than noise?
//
//  * Each bar's move is divided by the volatility known before it (an EWMA of
//    squared returns), so a calm week and a wild one count alike.
//  * The trend over the last L bars is the sum of those moves over sqrt(L): a
//    z-score. For a market that is pure noise it is about standard normal at
//    every scale, so |z| < 1 is noise (grey), 2 is clear, 3 or more almost
//    never happens by chance. 15 scales, about half an octave apart.
//  * Strength (-1..+1): how much the scales from 4 to 128 bars agree, each one
//    counted as z / 2 capped at +-1.
//  * Turns: the tide turns up when strength first reaches +0.6 (the trend is
//    up at almost every scale), down at -0.6; another turn the same way needs
//    strength to fall back below 0.3 first.
//  * Record, walk-forward: every turn is traded on paper the same way (enter
//    at the next bar's open, hold `hold` bars, costs charged). A turn is STRONG
//    only when the turns the same way that had already finished before it had
//    a clearly positive record on this series (the average is shrunk toward
//    zero, so a few lucky turns are not enough).
//  * Tide bars: each bar is drawn as its high-low range with a mark where it closed,
//    gray unless its own move (from the previous close) was bigger than noise.
//  * Tendency: on this series, do turns carry on, snap back, or neither?
//  * Luck: the same chart on the same bars in a random order, where no pattern
//    can be real: how often turns happen there and how they do.
//
// Measured on EURUSD 1h, Google, S&P 500 and Nasdaq daily before it was built:
// turns are about as frequent on real prices as on shuffled ones, they carried
// on slightly on EURUSD and snapped back slightly on the stock indices, and no
// version of them beat chance by a margin that would survive costs everywhere.
// The chart says which way each market leans and how sure that is; it does
// not promise that the next turn wins.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::tide {

constexpr int kScales = 15;
// Bars in each scale, about half an octave apart.
constexpr std::array<int, kScales> kScaleBars = {2, 3, 4, 6, 8, 11, 16, 23, 32, 45, 64, 91, 128, 181, 256};
// The scales strength is made of: 4 to 128 bars.
constexpr int kStrengthFirst = 2, kStrengthLast = 12;

struct Settings {
    int hold = 10;           // bars each turn's paper trade is held
    double turnAt = 0.6;     // strength that makes a turn
    double rearmAt = 0.3;    // strength must come back inside this before the next turn the same way
    double strongT = 2.0;    // evidence a strong turn needs (shrunk t-statistic)
    int minSamples = 12;     // finished past turns the same way needed before any verdict
    double priorTrades = 6;  // shrinkage: this many imaginary break-even turns are added
    double costPct = 0.15;   // round trip fees and slippage, % of the price
    int volHalfLife = 30;    // bars
};

struct Signal {
    size_t bar = 0;
    int dir = 0;              // +1 up, -1 down
    double strength = 0;      // at the turn
    double entry = 0;         // close of the turn bar (where the chart draws it)
    int samples = 0;          // finished past turns the same way
    int wins = 0;             // how many of them went the right way, after costs
    double avgPct = 0;        // their average result after costs, % of the price
    double t = 0;             // evidence: shrunk mean / standard error of the normalized results
    bool strong = false;
    // This turn's own paper trade, once it has finished.
    bool done = false;
    double outcomePct = 0;    // after costs
    double outcomeZ = 0;      // after costs, in volatilities over the hold
    size_t exitBar = 0;
};

// What turns did afterwards on this series.
struct Record {
    int signals = 0, finished = 0, wins = 0;
    double avgPct = 0;
    double t = 0;             // mean / standard error of the normalized results
};

struct Output {
    // z[k][i]: the trend over the last kScaleBars[k] bars at bar i (NaN while warming up).
    std::array<std::vector<float>, kScales> z;
    std::vector<double> strength;  // -1..+1 (NaN while warming up)
    // Each bar's own move (close to close, so a gap counts) in noise units: what a Tide bar is
    // colored by. Gray below 1, then leaning, clear and very clear like the spectrum. NaN while warming up.
    std::vector<float> bar;
    std::vector<Signal> signals;   // every turn, in bar order
    Record all, strong, up, down;  // all turns; strong ones; by direction
    int tendency = 0;              // +1 turns carry on here, -1 they snap back, 0 neither (yet)
    std::string verdict;           // the state now, in plain words
};

// `barSeconds` (the timeframe) lets the verdict speak in hours and days; 0 = in bars.
// When `lastForming`, the last candle is still open: it is drawn, but no turn is
// taken on it (it could vanish before the candle closes).
Output compute(const std::vector<Candle>& c, const Settings& s = {}, double barSeconds = 0, bool lastForming = false);

// +1 / -1 on bars where the tide turns up / down (all turns, or strong ones only).
std::vector<double> turnSeries(const Output& o, size_t n, bool strongOnly);

// The same chart on shuffled prices (the bars' moves in a random order).
struct Luck {
    int runs = 0;
    double turnsPer1000 = 0;   // turns per 1000 bars
    int finished = 0, wins = 0;
    double avgPct = 0;
    double strongPer1000 = 0;
};
Luck luckBaseline(const std::vector<Candle>& c, const Settings& s = {}, int runs = 3, unsigned seed = 4242);

// Short time for a scale: "45m", "16h", "5d", or "32 bars" without a timeframe.
std::string scaleText(int bars, double barSeconds);
// How a z-score reads: "noise", "leaning", "clear", "very clear".
const char* zWord(double z);

}  // namespace cw::tide
