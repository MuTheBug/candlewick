// The bars a strategy reads its signals from, as shown on the chart:
// ordinary candles, Heikin-Ashi candles, Renko bricks, equal-volume candles or
// pulse candles.
//
// Heikin-Ashi and Renko prices are not real trades: a Heikin-Ashi close is an
// average, and a Renko brick shows a price the market may have jumped past.
// An equal-volume candle spans as many real candles as it takes to trade a
// fixed volume, and a pulse candle as many as it takes the price to move a
// fixed amount, so both close at irregular times.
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
    enum class Kind { Candles, HeikinAshi, Renko, Volume, Pulse };
    Kind kind = Kind::Candles;
    double renkoBox = 0;   // price size of one brick (Renko only)
    double barVolume = 0;  // volume (quote turnover, e.g. USDT) in one candle (Volume only)
    double pulseUnit = 0;  // movement in one candle, log-variance units (Pulse only, see pulse.hpp)

    bool plain() const { return kind == Kind::Candles; }
    // False when a Renko box, a candle volume or a pulse unit is missing.
    bool complete() const {
        return (kind != Kind::Renko || renkoBox > 0) && (kind != Kind::Volume || barVolume > 0) &&
               (kind != Kind::Pulse || pulseUnit > 0);
    }
    // e.g. "Renko bricks of 52.3", "volume candles of 12.5M", "pulse candles of 1.2% movement"
    std::string label() const;
    // "", "Heikin-Ashi", "Renko 52.3", "Volume 12.5M" or "Pulse 1.2%" (for tables)
    std::string shortLabel() const;
    std::string explanation() const;  // one paragraph for the AI and the UI
    // What one signal bar is called in messages: "bar", "brick", "volume candle" or "pulse candle".
    std::string barWord() const;
    bool operator==(const BarSource& o) const {
        return kind == o.kind && (kind != Kind::Renko || renkoBox == o.renkoBox) &&
               (kind != Kind::Volume || barVolume == o.barVolume) && (kind != Kind::Pulse || pulseUnit == o.pulseUnit);
    }
};

struct SignalSeries {
    BarSource source;
    std::vector<Candle> bars;        // what the strategy sees
    std::vector<size_t> realIndex;   // bars[i] completed at the close of real candle realIndex[i]
};

// Builds the signal bars from real closed candles. Renko uses the given box on
// the same price grid as the chart (multiples of the box). Volume and pulse
// candles only include candles that are complete (the one still filling is
// left out).
SignalSeries makeSignalSeries(const std::vector<Candle>& real, const BarSource& src);

}  // namespace cw::bt
