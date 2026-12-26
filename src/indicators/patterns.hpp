// Classic chart patterns found on confirmed swing highs and lows, and the bar
// that breaks out of each.
//
// Everything is causal. Swings come from levels::ZigZag: a swing is known only
// `swing` bars after it, at the close that confirms it. A pattern forms at the
// close that confirms its last swing, and from the next bar on it waits for a
// close beyond one of its lines:
//
//   Falling wedge        two lower highs and two lower lows, the lines closing
//                        in (the highs fall faster): bullish, buy a close above
//                        the upper line.
//   Rising wedge         the mirror: bearish, sell a close below the lower line.
//   Ascending triangle   flat highs (the upper line moves less than `tol` x ATR
//                        from the first swing to the last) and rising lows: bullish.
//   Descending triangle  flat lows and falling highs: bearish.
//   Symmetrical triangle falling highs and rising lows: trades the side it breaks.
//   Double bottom        two lows within `tol` x ATR after a fall, a high between
//                        them (the neckline): bullish, buy a close above it.
//   Double top           the mirror: bearish.
//   Inverse head and     three lows, the middle one lowest, the outer two at
//   shoulders            similar depths: bullish, buy a close above the neckline
//                        through the two highs between them.
//   Head and shoulders   the mirror: bearish.
//   Bull flag            a fast rise (the pole, at least 2 x `minHeight` ATR), a
//                        pullback of at most half of it, then a close above the
//                        flag's upper line: bullish.
//   Bear flag            the mirror: bearish.
//
// Wedges and triangles need a height of `minHeight` x ATR(14) where they start
// and must narrow by a fifth or more; doubles and heads and shoulders need the
// same height from the neckline. Until it breaks out, every close since the
// pattern's first swing stayed within its lines (closes before its last swing
// within `tol` x ATR of them). A pattern ends without a trade when a close goes
// `tol` x ATR beyond its other line, when it has waited as long as it took to
// form (at least 2 x `swing` bars), or when a wedge or triangle is a tenth as
// wide as it started. With `volume` above 0, a breakout bar must also trade
// `volume` times the average of the 20 bars before it, or the pattern ends.
//
// Each of the five families (wedges, triangles, doubles, heads and shoulders,
// flags) keeps its own newest pattern; a newer one of the same family replaces
// it, and so does a change to one of its swings.
#pragma once

#include <array>
#include <cstddef>
#include <vector>

#include "core/types.hpp"

namespace cw::patterns {

using Series = std::vector<double>;

enum class Kind : int {
    None = 0,
    FallingWedge,
    RisingWedge,
    AscendingTriangle,
    DescendingTriangle,
    SymmetricalTriangle,
    DoubleBottom,
    DoubleTop,
    InverseHeadShoulders,
    HeadShoulders,
    BullFlag,
    BearFlag,
};
constexpr int kKinds = 12;  // with None

enum class Family : int { Wedge = 0, Triangle, Double, HeadShoulders, Flag };
constexpr int kFamilies = 5;

const char* name(Kind k);
const char* name(Family f);
Family familyOf(Kind k);
int expectedDir(Kind k);  // +1 bullish, -1 bearish, 0 either way (symmetrical triangle)

struct Params {
    int swing = 5;           // bars each side of a swing high or low
    double minHeight = 2.0;  // in ATR(14)
    double tol = 0.5;        // prices within tol x ATR(14) count as equal
    double volume = 0;       // breakout bar volume >= volume x 20-bar average (0 = off)
};

// The lines of a pattern: price = a + b * (bar - x0).
struct Line {
    double a = 0, b = 0;
    size_t x0 = 0;
    double at(size_t bar) const { return a + b * (static_cast<double>(bar) - static_cast<double>(x0)); }
};

struct Pattern {
    Kind kind = Kind::None;
    std::vector<size_t> bars;  // its swings, oldest first
    std::vector<double> prices;
    size_t from = 0;           // first bar of the pattern proper (a flag starts after its pole)
    size_t formed = 0;         // the close that confirmed its last swing
    size_t end = 0;            // the breakout bar, or the last bar while it is still waiting
    int dir = 0;               // +1 broke up, -1 broke down, 0 still waiting at the last bar
    Line upper, lower;
    double height = 0;         // the classic measured move
};

struct Out {
    Series signal;                            // +1 / -1 / 0 from any family; NaN in the warm-up
    std::array<Series, kFamilies> family;     // the same, one family each
    Series kind;                              // Kind broken out of at this bar (0 none)
    Series upper, lower;                      // the newest waiting pattern's lines, from the bar it formed
    std::vector<Pattern> patterns;            // every breakout, then the patterns still waiting at the last bar
};

Out detect(const std::vector<Candle>& c, const Params& p);

}  // namespace cw::patterns
