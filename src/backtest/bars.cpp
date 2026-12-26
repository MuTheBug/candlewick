#include "backtest/bars.hpp"

#include <algorithm>
#include <cmath>

#include "core/util.hpp"
#include "indicators/indicators.hpp"
#include "indicators/pulse.hpp"

namespace cw::bt {

namespace {
// A box size with 4 significant digits, like a price: 52.3, 0.73, 0.0000123.
std::string boxText(double b) {
    if (!(b > 0)) return "0";
    int decimals = std::clamp(3 - static_cast<int>(std::floor(std::log10(b))), 0, 12);
    std::string s = fmt(b, decimals);
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s;
}

// About how far one pulse candle moves: "1.2%", "0.35%".
std::string pulseText(double unit) {
    double pct = pulse::unitPct(unit);
    return fmt(pct, pct >= 10 ? 0 : pct >= 1 ? 1 : 2) + "%";
}
}  // namespace

std::string BarSource::label() const {
    switch (kind) {
        case Kind::HeikinAshi: return "Heikin-Ashi candles";
        case Kind::Renko: return "Renko bricks of " + boxText(renkoBox);
        case Kind::Volume: return "volume candles of " + fmtCompact(barVolume);
        case Kind::Pulse: return "pulse candles of " + pulseText(pulseUnit) + " movement";
        case Kind::Candles: break;
    }
    return "candles";
}

std::string BarSource::shortLabel() const {
    switch (kind) {
        case Kind::HeikinAshi: return "Heikin-Ashi";
        case Kind::Renko: return "Renko " + boxText(renkoBox);
        case Kind::Volume: return "Volume " + fmtCompact(barVolume);
        case Kind::Pulse: return "Pulse " + pulseText(pulseUnit);
        case Kind::Candles: break;
    }
    return "";
}

std::string BarSource::barWord() const {
    switch (kind) {
        case Kind::Renko: return "brick";
        case Kind::Volume: return "volume candle";
        case Kind::Pulse: return "pulse candle";
        default: break;
    }
    return "bar";
}

std::string BarSource::explanation() const {
    switch (kind) {
        case Kind::HeikinAshi:
            return "Signals are read on Heikin-Ashi candles (smoothed: close = average of open, high, low and close; "
                   "open = midpoint of the previous Heikin-Ashi candle). Indicators are computed on them. Orders fill "
                   "at REAL prices: the next real candle's open, and stops and targets are checked on real highs and lows.";
        case Kind::Renko:
            return "Signals are read on Renko bricks of " + boxText(renkoBox) +
                   " (a new brick forms each time the close moves one brick further, or two bricks to reverse; time "
                   "does not matter). Indicators, 'shift' and max_bars count bricks, and ATR on bricks is about one "
                   "brick. Orders fill at REAL prices: the open of the real candle after the one that completed the "
                   "brick, and stops and targets are checked on real highs and lows.";
        case Kind::Volume:
            return "Signals are read on equal-volume candles: each one closes when " + fmtCompact(barVolume) +
                   " of volume (quote currency, e.g. USDT) has traded since the previous one, so quiet hours merge "
                   "into one candle and busy hours give more candles (a real candle is never split). Time does not "
                   "matter. Indicators, 'shift' and max_bars count volume candles, and volume on them is about "
                   "constant. Orders fill at REAL prices: the open of the real candle after the one that completed "
                   "the volume candle, and stops and targets are checked on real highs and lows.";
        case Kind::Pulse:
            return "Signals are read on pulse candles: each one closes when the price has moved a fixed amount since "
                   "the previous one (realized variance from each real candle's high-low range plus gaps; one pulse "
                   "candle moves about " + pulseText(pulseUnit) + "), so quiet hours merge into one candle and busy "
                   "hours give more candles (a real candle is never split). Every candle carries about the same amount "
                   "of movement; time does not matter. Indicators, 'shift' and max_bars count pulse candles, and ATR on "
                   "them is about constant. Orders fill at REAL prices: the open of the real candle after the one that "
                   "completed the pulse candle, and stops and targets are checked on real highs and lows.";
        case Kind::Candles: break;
    }
    return "Signals are read on the ordinary candles of the timeframe.";
}

SignalSeries makeSignalSeries(const std::vector<Candle>& real, const BarSource& src) {
    SignalSeries s;
    s.source = src;
    if (src.kind == BarSource::Kind::Volume) {
        if (src.barVolume > 0) s.bars = ind::volumeCandles(real, src.barVolume, &s.realIndex);
        return s;
    }
    if (src.kind == BarSource::Kind::Pulse) {
        if (src.pulseUnit > 0) s.bars = pulse::build(real, src.pulseUnit, &s.realIndex);
        return s;
    }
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
