// The bars a strategy reads its signals from, as shown on the chart:
// ordinary candles, Heikin-Ashi candles, Renko bricks or equal-volume candles.
//
// Heikin-Ashi and Renko prices are not real trades: a Heikin-Ashi close is an
// average, and a Renko brick shows a price the market may have jumped past.
// An equal-volume candle spans as many real candles as it takes to trade a
// fixed volume, so it closes at an irregular time.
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
    // Stored as numbers in saved state: append new kinds at the end.
    enum class Kind { Candles, HeikinAshi, Renko, Volume };
    Kind kind = Kind::Candles;
    double renkoBox = 0;   // price size of one brick (Renko only)
    double barVolume = 0;  // volume (quote turnover, e.g. USDT) in one candle (Volume only)

    bool plain() const { return kind == Kind::Candles; }
    // False when a Renko box or a candle volume is missing.
    bool complete() const {
        return (kind != Kind::Renko || renkoBox > 0) && (kind != Kind::Volume || barVolume > 0);
    }
    std::string label() const;        // e.g. "Renko bricks of 52.3", "volume candles of 12.5M"
    std::string shortLabel() const;   // "", "Heikin-Ashi", "Renko 52.3" or "Volume 12.5M" (for tables)
    std::string explanation() const;  // one paragraph for the AI and the UI
    // What one signal bar is called in messages: "bar", "brick" or "volume candle".
    std::string barWord() const;
    bool operator==(const BarSource& o) const {
        return kind == o.kind && (kind != Kind::Renko || renkoBox == o.renkoBox) &&
               (kind != Kind::Volume || barVolume == o.barVolume);
    }
};

struct SignalSeries {
    BarSource source;
    std::vector<Candle> bars;        // what the strategy sees
    std::vector<size_t> realIndex;   // bars[i] completed at the close of real candle realIndex[i]
};

// Builds the signal bars from real closed candles. Renko uses the given box on
// the same price grid as the chart (multiples of the box). Volume candles only
// include candles that are complete (the one still filling is left out).
SignalSeries makeSignalSeries(const std::vector<Candle>& real, const BarSource& src);

}  // namespace cw::bt
