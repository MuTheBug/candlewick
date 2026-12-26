// Chart methods from the twelve-methods study (docs/methods-study.md): Ichimoku, market profile,
// Gann's HiLo activator, volume spread analysis, point and figure, Renko, Andrews' pitchfork and
// smart-money structure. Each gives the trade rule the study measured, and the lines the chart draws.
//
// Everything is read on closed bars: a signal at bar i uses bars up to i only, and a swing counts from
// the bar that confirms it. Longs and shorts follow the same rule on mirrored prices; when both fire
// on one bar there is no signal.
#pragma once

#include <cstddef>
#include <vector>

#include "core/types.hpp"

namespace cw::methods {

using Series = std::vector<double>;

// One trade rule, per bar. `stop` and `target` are given on signal bars only (NaN elsewhere, and where
// the rule has no target); the stop is never nearer to the close than one ATR(14).
struct Rule {
    Series signal;  // +1 buy, -1 sell, 0 nothing
    Series stop, target;
};

// Ichimoku's Tenkan / Kijun cross (the indicator's Conversion and Base lines, ind::ichimoku): the
// Conversion line crosses above the Base line while the close is above the cloud drawn at that bar
// (the spans of `ahead` bars before): buy. Stop 0.1 ATR under the lower of the cloud and the Base
// line, no target: the trade is meant to run until the lines cross back.
Rule tkCross(const std::vector<Candle>& c, int conversion, int base, int spanB, int ahead);

// Market profile (auction market theory). Each session's volume is spread over the prices it traded
// at, in 60 steps: the point of control is the price with the most of it, the value area the 70%
// around that. The lines are the last whole session's.
//   Acceptance: the session opened below the last value area's high, and two closes in a row are
//   above it: buy, once a session. Stop at the point of control, target the value area's height above
//   the close. The mirror below the value area's low sells.
enum class Session { Auto, Day, Week, Month };  // UTC; weeks start on Monday
Session autoSession(double barSeconds);         // under 1h: day; 1h to under 1D: week; 1D and longer: month
struct Profile {
    Series high, poc, low;
    Rule acceptance;
};
Profile marketProfile(const std::vector<Candle>& c, Session session = Session::Auto);

// Gann's HiLo activator: up after a close above the average high of the `length` bars before, down
// after a close below their average low, else unchanged.
struct HiLo {
    Series state;  // +1 up, -1 down, 0 before the first turn
    Series line;   // the average low while up, the average high while down
};
HiLo hilo(const std::vector<Candle>& c, int length);

// Volume spread analysis: effort (volume) with result (range).
//   Effort with result: a bar of at least `volume` x the average volume of the 20 bars before and 1.3
//   ATR(14) that closes in the top 30% of its range and above the high of the 20 bars before: buy.
//   Stop under its low. The mirror sells.
// Pressure: where bars closed in their range, weighted by their volume (at most 5 x the average), an
// average over `pressure` bars: +1 all buying, -1 all selling. The trade is over when it turns.
struct Effort {
    Series pressure;
    Rule effort;
};
Effort effort(const std::vector<Candle>& c, double volume, int pressure);

// Point and figure on closes, three-box reversal. The box is `box` x the average ATR(14) of the last
// 100 bars as a share of the price, set when a column starts. Boxes lie on fixed price levels, whole
// multiples of the box, so a history that starts at another bar gives the same columns.
//   Double top: a column of X passes the last column of X: buy, once a column. Stop one box below
//   the column of O in between. Its mirror, the double bottom, sells.
//   Triple top: the same when the last two columns of X ended within a box of each other.
struct PointFigure {
    Series top, bottom;  // the current column
    Series column;       // +1 X, -1 O
    Series state;        // the last double top (+1) or double bottom (-1)
    Rule doubleTop, tripleTop;
};
PointFigure pointFigure(const std::vector<Candle>& c, double box);

// Renko bricks on closes, sized and placed like the point and figure boxes; a turn needs two bricks.
//   Breakout: the bricks pass the highest of the last 20: buy; the lowest: sell. Stop under the lowest
//   of the last 10.
struct Bricks {
    Series high, low;  // the highest and lowest of the last 20 bricks
    Series state;      // the last breakout's side
    Rule breakout;
};
Bricks bricks(const std::vector<Candle>& c, double box);

// Andrews' pitchfork on the last three swings (`swing` bars each side, the first leg at least 2 ATR).
// The median line runs from the first swing (Schiff: from the middle of the first leg) through the
// middle of the second leg, with a parallel through each end of it.
//   Hagopian: after high, low, high, a close above the upper parallel without the price ever reaching
//   the median line: buy. Stop below the low since the last swing, target the parallel's distance to
//   the median line above the close.
struct Pitchfork {
    struct Fork {
        size_t bar[3] = {0, 0, 0};
        double price[3] = {0, 0, 0};
        size_t from = 0, to = 0;  // the bars it was in force
        double slope = 0, middleBar = 0, middle = 0;  // the median line: middle + slope x (bar - middleBar)
        double median(double b) const { return middle + slope * (b - middleBar); }
    };
    std::vector<Fork> forks;
    Series median, upper, lower;
    Rule hagopian;
};
Pitchfork pitchfork(const std::vector<Candle>& c, int swing, bool schiff);

// Smart-money structure on swings of `swing` bars each side.
//   A close above the last swing high is a break of structure (BOS) when the structure was up already,
//   a change of character (CHoCH) when it was not. Stop under the low since that swing high, target
//   that distance above the close.
struct Structure {
    struct Break {
        size_t swing = 0, bar = 0;  // the swing, and the bar that closed through it
        double price = 0;           // the swing's
        bool up = false, choch = false;
    };
    std::vector<Break> breaks;
    Series high, low;  // the last swing high and low
    Series state;      // +1 up, -1 down
    Rule bos, choch;
};
Structure structure(const std::vector<Candle>& c, int swing);

}  // namespace cw::methods
