// Technical indicators.
//
// The first half of this header is plain math on price series. Every
// function returns a vector the same length as its input, with NaN where the
// indicator is not yet defined (the warm-up period).
//
// The second half is a registry that describes each indicator for the UI:
// its parameters, whether it draws over the price chart or in its own pane,
// and how to turn the math into drawable lines.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/types.hpp"

namespace cw::ind {

using Series = std::vector<double>;

// ---- Price series extraction -------------------------------------------------
Series closes(const std::vector<Candle>& c);
Series highs(const std::vector<Candle>& c);
Series lows(const std::vector<Candle>& c);
Series volumes(const std::vector<Candle>& c);
Series typicalPrice(const std::vector<Candle>& c);  // (h + l + c) / 3

// ---- Moving averages and statistics ------------------------------------------
Series sma(const Series& src, int n);
Series ema(const Series& src, int n);   // seeded with the SMA of the first n values
Series rma(const Series& src, int n);   // Wilder's smoothing (alpha = 1/n)
Series wma(const Series& src, int n);   // linearly weighted
Series hma(const Series& src, int n);   // Hull moving average
Series stdev(const Series& src, int n); // population standard deviation
Series highest(const Series& src, int n);
Series lowest(const Series& src, int n);

// ---- Indicators --------------------------------------------------------------
Series trueRange(const std::vector<Candle>& c);
Series atr(const std::vector<Candle>& c, int n);
Series rsi(const Series& src, int n);

struct MacdOut { Series macd, signal, hist; };
MacdOut macd(const Series& src, int fast, int slow, int signal);

struct BandsOut { Series upper, mid, lower; };
BandsOut bollinger(const Series& src, int n, double k);
BandsOut keltner(const std::vector<Candle>& c, int n, int atrLen, double mult);
BandsOut donchian(const std::vector<Candle>& c, int n);

// Volume-weighted average price, reset at every UTC day boundary.
Series vwap(const std::vector<Candle>& c);

// `up` holds the trailing stop while the trend is up (NaN otherwise) and
// `down` while it is down; `dir` is +1 / -1 per bar (0 during warm-up).
struct SupertrendOut { Series up, down; std::vector<int> dir; };
SupertrendOut supertrend(const std::vector<Candle>& c, int atrLen, double mult);

Series psar(const std::vector<Candle>& c, double start, double inc, double max);

// Lines are NOT shifted: span A/B belong `displacement` bars in the future
// and the lagging span `displacement` bars in the past. The chart shifts them.
struct IchimokuOut { Series tenkan, kijun, spanA, spanB, chikou; };
IchimokuOut ichimoku(const std::vector<Candle>& c, int conv, int base, int spanB);

struct StochOut { Series k, d; };
StochOut stochastic(const std::vector<Candle>& c, int kLen, int kSmooth, int dLen);
StochOut stochRsi(const Series& src, int rsiLen, int stochLen, int kSmooth, int dLen);

struct AdxOut { Series adx, plusDi, minusDi; };
AdxOut adx(const std::vector<Candle>& c, int n);

Series cci(const std::vector<Candle>& c, int n);
Series obv(const std::vector<Candle>& c);
Series mfi(const std::vector<Candle>& c, int n);
Series williamsR(const std::vector<Candle>& c, int n);

// Heikin-Ashi candles (same timestamps and volume, smoothed OHLC).
std::vector<Candle> heikinAshi(const std::vector<Candle>& c);

// Traditional Renko bricks built from closes. Bricks sit on a grid of
// multiples of `box`; continuing needs a 1-box move, reversing a 2-box move.
// Each brick's `t` is the open time of the candle that completed it and its
// `v` is the volume traded since the previous brick. Stops at `maxBricks`.
std::vector<Candle> renko(const std::vector<Candle>& c, double box, size_t maxBricks = 50000);

// Box size from the latest ATR value (TradingView's default Renko method).
double renkoAtrBox(const std::vector<Candle>& c, int atrLength);

// The volume a candle is measured by for equal-volume candles: its turnover in
// the quote currency (USDT for linear contracts) when the exchange reports it,
// else its base volume. Turnover stays comparable when the price moves a lot.
inline double candleVolume(const Candle& k) { return k.turnover > 0 ? k.turnover : k.v; }

// Equal-volume candles: each one closes at the end of the real candle where
// the volume traded since the previous one reaches `perCandle`, so quiet
// hours merge into one candle and every busy candle stands on its own (a real
// candle is never split). Each candle's `t` is the open time of its first real
// candle, `o`/`c` the first open and last close, `h`/`l` the extremes, `v` and
// `turnover` the sums. `completedAt[i]`, when given, receives the index of the
// real candle whose close completed candle i. The last, still filling candle
// is only included when `includeForming` (charts; never for signals).
//
// A candle at least as big as `perCandle` always closes a volume candle, so
// two builds that start at different points line up again after the first
// such candle: trimming old history does not move the recent boundaries.
std::vector<Candle> volumeCandles(const std::vector<Candle>& c, double perCandle,
                                  std::vector<size_t>* completedAt = nullptr, bool includeForming = false,
                                  size_t maxCandles = 50000);

// Default size of an equal-volume candle: the average volume of the real
// candles (each volume candle then holds an ordinary candle's worth of trading).
double averageCandleVolume(const std::vector<Candle>& c);

// ---- Registry ----------------------------------------------------------------

// Colors are packed like ImGui's IM_COL32: 0xAABBGGRR.
constexpr uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return (uint32_t(a) << 24) | (uint32_t(b) << 16) | (uint32_t(g) << 8) | uint32_t(r);
}

enum class Pane { Overlay, Separate };
enum class Draw { Line, Histogram, Dots, Step };

struct ParamSpec {
    const char* name;
    double def, min, max;
    bool integer;
};

struct OutLine {
    std::string name;
    Series v;
    uint32_t color;
    Draw draw = Draw::Line;
    float width = 1.5f;
    int shift = 0;              // bars to shift right (+) or left (-) when drawn
    std::vector<int8_t> sign;   // optional per-bar color selector for histograms
    bool hidden = false;        // computed for strategies but not drawn
};

// Shaded area between lines[a] and lines[b].
struct OutBand {
    int a, b;
    uint32_t colorAbove;  // used where lines[a] >= lines[b]
    uint32_t colorBelow;  // used where lines[a] <  lines[b]
};

// A drawing over bar indices and prices (chart patterns): a polyline, with an optional
// text at its last point. Drawings are for the eye only; strategies read the lines.
struct OutPath {
    std::vector<size_t> bar;
    std::vector<double> price;
    uint32_t color = 0xFFFFFFFFu;
    float width = 1.5f;
    bool dashed = false;
    std::string text;       // drawn at the last point
    bool textAbove = true;  // above that point, else below
    std::vector<std::string> labels;  // optional text at each point (Elliott wave numbers): above highs, below lows
};

struct Output {
    std::vector<OutLine> lines;
    std::vector<OutBand> bands;
    std::vector<OutPath> paths;  // overlay drawings; `pathColor` is their legend color
    uint32_t pathColor = 0;
    std::vector<double> levels;  // horizontal guide lines (e.g. RSI 30 / 70)
    double fixedMin = 0, fixedMax = 0;  // y-range for bounded oscillators (both 0 = auto)
};

struct IndicatorDef {
    const char* id;
    const char* name;
    const char* description;
    Pane pane;
    std::vector<ParamSpec> params;
    std::function<Output(const std::vector<Candle>&, const std::vector<double>&, uint32_t color)> compute;
};

const std::vector<IndicatorDef>& registry();
const IndicatorDef* find(std::string_view id);

// A configured indicator on the chart.
struct Instance {
    int uid = 0;
    std::string id;
    std::vector<double> params;
    uint32_t color = rgba(41, 182, 246);
    bool visible = true;
};

Instance makeInstance(const IndicatorDef& def, int uid, uint32_t color);
std::string label(const Instance& inst);  // e.g. "RSI 14"

}  // namespace cw::ind
