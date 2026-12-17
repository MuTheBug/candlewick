// Price levels: Fibonacci clusters and support / resistance from higher
// timeframes (MTF). Both find zones where several independent levels agree,
// then mark the bars that react to the nearest zone.
//
// Everything is causal: a swing counts only from the bar that confirms it (the
// `swing` bars after it closed without a higher high or lower low), a higher-
// timeframe candle only once it has closed, and the zones shown at bar i are
// the ones known at its close. A signal at bar i uses the zones known at bar
// i-1, so the line drawn at bar i-1 is the one the next bar is checked against.
//
// Fibonacci clusters: swings at three sizes (5, 13 and 34 bars each side). For
// each size, the last `legs` legs between alternating swing highs and lows give
// retracements (0.382, 0.5, 0.618, 0.786 back toward the leg's start) and
// extensions (1.272, 1.618 of the leg beyond its end). Levels within `zoneAtr`
// x ATR(14) of each other form a zone; a zone needs levels from at least
// `minHits` different legs (the same leg found at two sizes counts once; 4 by
// default, the setting chosen on 2020-2023).
//
// MTF support / resistance: the two timeframes above the chart's (15m -> 1h and
// 4h, 1h -> 4h and 1D, 4h -> 1D and 1W, 1D -> 1W and 1 month; weeks start on
// Monday, all in UTC). Swing highs and lows there (2 candles each side), the
// last `pivots` of each kind per timeframe, weigh 1 on the nearer timeframe and
// 2 on the farther. Levels within `zoneAtr` x ATR(14) of the nearer timeframe
// form a zone; a zone needs a weight of `minStrength` (3: both timeframes
// agree, or three swings of the nearer one).
//
// A zone is support while the close is above it and resistance while below
// (a broken level changes role). The nearest of each is shown.
//
// Bounce: +1 when a bar dips to the support zone (low at or below its top +
// 0.1 ATR, but not more than 0.5 ATR below its bottom) and closes back above
// its top as a rising bar (close > open); -1 the mirror at resistance.
// Breakout: +1 when a rising bar closes above the whole resistance zone; -1 when
// a falling bar closes below the whole support zone.
#pragma once

#include <vector>

#include "core/types.hpp"

namespace cw::levels {

using Series = std::vector<double>;

struct Swing {
    size_t bar = 0;        // the swing's own bar
    size_t confirmed = 0;  // the bar whose close confirmed it
    double price = 0;
    bool high = false;
};

struct Zone {
    double lo = 0, hi = 0;
    double strength = 0;  // legs (Fibonacci) or weight (MTF) agreeing on it
};

struct Out {
    // Nearest zone below / above the close at each bar (NaN when there is none).
    Series supLo, supHi, resLo, resHi;
    Series supStrength, resStrength;
    Series bounce;    // +1 / -1 / 0 (NaN in the warm-up)
    Series breakout;  // +1 / -1 / 0 (NaN in the warm-up)
    std::vector<Zone> zones;  // every zone known at the last bar
};

struct FibParams {
    int minHits = 4;
    double zoneAtr = 0.25;
    int legs = 3;
    // Research only: shift every level by a fixed pseudo-random 1-3% up or down
    // (0 = off). With it on, the zones are lines of the same density in the
    // wrong places: what the real ones earn above that is what the levels add.
    int placebo = 0;
};

struct MtfParams {
    double minStrength = 3;
    double zoneAtr = 0.25;
    int pivots = 8;
    int placebo = 0;  // as in FibParams
};

Out fibClusters(const std::vector<Candle>& c, const FibParams& p);
Out mtfLevels(const std::vector<Candle>& c, const MtfParams& p);

// The two higher timeframes MTF levels read for bars of `barSeconds` (0 when
// there is none: shorter than 1 minute, or 1 week and longer). A timeframe of
// 2592000 seconds is the calendar month.
void mtfTimeframes(double barSeconds, double* htf1, double* htf2);

// Swing highs / lows confirmed `swing` bars after them; for tests and charts.
std::vector<Swing> swings(const std::vector<double>& h, const std::vector<double>& l, int swing);

// Alternating swing highs and lows of one size, built bar by bar: `list` is the
// list as known at the close of the last bar passed to update(). A swing high at
// bar j needs a high above the `swing` bars before it and at or above the
// `swing` bars after it, so it is confirmed at bar j + swing. A swing of the
// same kind as the last one replaces it when it is more extreme. Chart
// patterns read the same swings.
class ZigZag {
public:
    explicit ZigZag(int swing) : L_(swing < 1 ? 1 : swing) {}
    // Swings confirmed at the close of bar i; true when the list changed.
    bool update(const std::vector<double>& h, const std::vector<double>& l, size_t i);
    std::vector<Swing> list;

private:
    int L_;
};

// Wilder's ATR, seeded with the average true range of the first n bars.
Series wilderAtr(const std::vector<double>& h, const std::vector<double>& l, const std::vector<double>& c, int n);

}  // namespace cw::levels
