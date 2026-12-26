// The Turtle trading rules (Richard Dennis and William Eckhardt, 1983) and
// Linda Raschke's Turtle Soup, which fades them. Everything is read on closed
// bars; a channel at bar i is the highest high / lowest low of the bars
// before i, never including bar i itself.
//
//   System 1           buy a close above the highest high of the last `entry`
//                      bars (20), sell a close below the lowest low; exit a long
//                      on a close below the lowest low of the last `exit` bars
//                      (10), a short on a close above the highest high.
//   System 1 filtered  System 1, skipped when the last breakout (taken or not,
//                      either way) would have been a winner: a trade from that
//                      breakout's close, stopped at 2 N, out at the exit channel,
//                      that did not lose. After a skipped breakout the
//                      `failsafe`-bar breakout (55) is taken instead, so a big
//                      move is not missed.
//   System 2           the same with `failsafe` bars to enter (55) and `entry`
//                      bars to exit (20): use a second copy with 55 / 20.
//   N                  the Turtles' volatility unit: Wilder's ATR of `nBars` (20).
//                      Their stop was 2 N; units were added every N / 2.
//   Turtle Soup        a new `entry`-bar low whose previous `entry`-bar low is at
//                      least 4 bars old, and the close back above that previous
//                      low: buy (the mirror at highs: sell).
//   Soup Plus One      the new low closed at or below the previous low; the next
//                      bar closes back above it: buy (mirror: sell).
#pragma once

#include <vector>

#include "core/types.hpp"

namespace cw::turtle {

using Series = std::vector<double>;

struct Params {
    int entry = 20;     // breakout channel (System 1), and the Soup's channel
    int exit = 10;      // exit channel (System 1)
    int failsafe = 55;  // System 1's failsafe breakout
    int nBars = 20;     // N = ATR of this many bars
};

struct Out {
    Series entryHigh, entryLow;  // highest high / lowest low of the `entry` bars before
    Series exitHigh, exitLow;    // the same over `exit` bars
    Series n;                    // N
    Series breakout;             // +1 / -1 System 1 breakout, 0 otherwise
    Series filtered;             // +1 / -1 System 1 with the skip rule and failsafe
    Series soup;                 // +1 / -1 Turtle Soup
    Series soupPlusOne;          // +1 / -1 Soup Plus One
    Series lastWon;              // 1 when the last breakout would have won, 0 lost, NaN none yet
};

Out compute(const std::vector<Candle>& c, const Params& p);

}  // namespace cw::turtle
