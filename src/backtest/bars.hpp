// The bars a strategy reads its signals from, as shown on the chart:
// ordinary candles, Heikin-Ashi candles or Renko bricks.
//
// Heikin-Ashi and Renko prices are not real trades: a Heikin-Ashi close is an
// average, and a Renko brick shows a price the market may have jumped past.
// So signals are read on these bars, but every order fills at a real price:
// each signal bar records the real candle whose close completed it, and the
// order fills at the open of the next real candle, with stops and targets
// checked against real highs and lows.
#pragma once

#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::bt {

struct BarSource {
    enum class Kind { Candles, HeikinAshi, Renko };
    Kind kind = Kind::Candles;
    double renkoBox = 0;  // price size of one brick (Renko only)

    bool plain() const { return kind == Kind::Candles; }
    std::string label() const;        // e.g. "Renko bricks of 52.3"
    std::string shortLabel() const;   // "", "Heikin-Ashi" or "Renko 52.3" (for tables)
    std::string explanation() const;  // one paragraph for the AI and the UI
    bool operator==(const BarSource& o) const { return kind == o.kind && (kind != Kind::Renko || renkoBox == o.renkoBox); }
};

struct SignalSeries {
    BarSource source;
    std::vector<Candle> bars;        // what the strategy sees
    std::vector<size_t> realIndex;   // bars[i] completed at the close of real candle realIndex[i]
};

// Builds the signal bars from real closed candles. Renko uses the given box on
// the same price grid as the chart (multiples of the box).
SignalSeries makeSignalSeries(const std::vector<Candle>& real, const BarSource& src);

}  // namespace cw::bt
