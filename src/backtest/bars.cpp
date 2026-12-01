#include "backtest/bars.hpp"

#include <algorithm>

#include "core/util.hpp"
#include "indicators/indicators.hpp"

namespace cw::bt {

std::string BarSource::label() const {
    switch (kind) {
        case Kind::HeikinAshi: return "Heikin-Ashi candles";
        case Kind::Renko: return "Renko bricks of " + fmtCompact(renkoBox);
        case Kind::Candles: break;
    }
    return "candles";
}

std::string BarSource::explanation() const {
    switch (kind) {
        case Kind::HeikinAshi:
            return "Signals are read on Heikin-Ashi candles (smoothed: close = average of open, high, low and close; "
                   "open = midpoint of the previous Heikin-Ashi candle). Indicators are computed on them. Orders fill "
                   "at REAL prices: the next real candle's open, and stops and targets are checked on real highs and lows.";
        case Kind::Renko:
            return "Signals are read on Renko bricks of " + fmtCompact(renkoBox) +
                   " (a new brick forms each time the close moves one brick further, or two bricks to reverse; time "
                   "does not matter). Indicators, 'shift' and max_bars count bricks, and ATR on bricks is about one "
                   "brick. Orders fill at REAL prices: the open of the real candle after the one that completed the "
                   "brick, and stops and targets are checked on real highs and lows.";
        case Kind::Candles: break;
    }
    return "Signals are read on the ordinary candles of the timeframe.";
}

SignalSeries makeSignalSeries(const std::vector<Candle>& real, const BarSource& src) {
    SignalSeries s;
    s.source = src;
    if (src.kind == BarSource::Kind::HeikinAshi) {
        s.bars = ind::heikinAshi(real);
    } else if (src.kind == BarSource::Kind::Renko && src.renkoBox > 0) {
        s.bars = ind::renko(real, src.renkoBox);
    } else {
        s.bars = real;
    }
    if (src.kind != BarSource::Kind::Renko) {
        s.realIndex.resize(s.bars.size());
        for (size_t i = 0; i < s.bars.size(); ++i) s.realIndex[i] = i;
        return s;
    }
    // A brick's time is the open time of the candle that completed it.
    s.realIndex.reserve(s.bars.size());
    for (const auto& b : s.bars) {
        auto it = std::lower_bound(real.begin(), real.end(), b.t, [](const Candle& k, double t) { return k.t < t; });
        s.realIndex.push_back(static_cast<size_t>(std::min<std::ptrdiff_t>(it - real.begin(), static_cast<std::ptrdiff_t>(real.size()) - 1)));
    }
    return s;
}

}  // namespace cw::bt
