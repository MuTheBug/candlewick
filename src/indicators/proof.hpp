// The Proof chart: real candles, read by how much evidence they carry.
//
// Ordinary charts show every wiggle with the same weight and draw signals that
// carry no record of whether they ever worked. This one:
//
//  * Fair value: a low-lag two-pole smoother of the close (Ehlers' SuperSmoother).
//  * Noise band: fair value +- the typical distance of the close from it (an EMA
//    of the squared residuals). A close inside the band is noise.
//  * State: up, down or noise, from the fair value's slope (in ATRs) and how
//    efficiently price travelled (Kaufman's efficiency ratio), with hysteresis so
//    it does not flicker. Strength 0..1 says how clear it is.
//  * Salience: how significant each candle's move was against the ATR, so a chart
//    can fade noise and let meaningful candles stand out. Prices are never changed.
//  * Signals: five setups in each direction (breakout of the noise band, pullback
//    to fair value in a trend, thrust candle, stretch reversion in noise, trend
//    start). Every occurrence is traded on paper the same way: enter at the next
//    bar's open, stop 1.5 ATR, target 2R, out after 30 bars, costs charged. A
//    signal is STRONG only when the same setup in the same direction already had
//    a clearly positive record on this series before it fired: only paper trades
//    that had finished by then count (walk-forward, no look-ahead), and the
//    average is shrunk toward zero so a few lucky trades are not enough.
//  * Ledger: what the strong signals the chart showed did afterwards, the
//    honest score of the chart itself on this market.
//  * Cone: where price is likely to be over the next bars (50% and 90% ranges),
//    from recent volatility and the drift the current state had in the past.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::proof {

enum Setup { Breakout = 0, Pullback, Thrust, Reversion, TrendStart, kSetups };
const char* setupName(int setup);  // "breakout", "pullback", ...

struct Settings {
    int fairLength = 20;      // smoother period (bars)
    double strongT = 2.0;     // evidence a signal needs (shrunk t-statistic)
    int minSamples = 12;      // finished past trades of the setup needed before any verdict
    double priorTrades = 6;   // shrinkage: this many imaginary break-even trades are added
    double stopAtr = 1.5, targetR = 2.0;
    int maxHold = 30;         // bars
    double costPct = 0.15;    // round trip fees and slippage, % of the price
    int coneBars = 12;
};

struct Signal {
    size_t bar = 0;
    int dir = 0;              // +1 long, -1 short
    int setup = 0;
    int samples = 0;          // finished past trades of this setup and direction
    double winRate = 0;       // share of them that made money (0..1)
    double avgR = 0;          // their average result in R, after costs
    double t = 0;             // evidence: shrunk mean / standard error
    bool strong = false;
    double entry = 0, stop = 0, target = 0;  // levels from the signal bar's close
    // This signal's own paper trade, once it has finished.
    bool done = false;
    double outcomeR = 0;
    size_t exitBar = 0;
};

// The strong signals the chart showed, and what they did afterwards.
struct Ledger {
    int signals = 0, wins = 0, open = 0;
    double avgR = 0, t = 0;
};

using Series = std::vector<double>;

struct Output {
    Series fair, bandHi, bandLo;
    std::vector<int8_t> state;    // +1 up, -1 down, 0 noise
    std::vector<float> salience;  // 0..1
    std::vector<float> strength;  // 0..1, how clear the trend is
    std::vector<Signal> signals;  // every setup that fired, strong or not, in bar order
    Ledger ledger;
    // After the last bar, k = 1..coneBars bars ahead (index k - 1).
    Series coneMid, cone50Lo, cone50Hi, cone90Lo, cone90Hi;
    double driftPerBar = 0, volPerBar = 0;  // log return per bar
    // How often the cone held the price on this series (each past bar's cone,
    // made from what was known then, checked coneBars later).
    int coneTests = 0;
    double cone50Hit = 0, cone90Hit = 0;
    std::string verdict;          // the state now, in plain words
};

Output compute(const std::vector<Candle>& c, const Settings& s = {});

// +1 / -1 on bars with a strong long / short signal, 0 elsewhere (the stronger
// one when both fire). The "proof" indicator's signal line, for strategies.
Series strongSignalSeries(const Output& o, size_t n);

// The same chart on shuffled prices: the bars' moves in a random order, so
// no pattern in them can be real. How many strong signals appear there by
// luck, and what they did, is the baseline the real ledger has to beat.
struct Luck {
    int runs = 0;
    double strongPer1000 = 0;  // strong signals per 1000 bars
    int finished = 0, wins = 0;
    double avgR = 0;
};
Luck luckBaseline(const std::vector<Candle>& c, const Settings& s = {}, int runs = 3, unsigned seed = 1234);

}  // namespace cw::proof
