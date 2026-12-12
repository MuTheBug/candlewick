// The Forecast chart: candles with the market's structure and its Wyckoff phase drawn on them,
// and a line to where the weighted readings expect the price 1 to 8 bars ahead, inside the band
// where 8 in 10 closes landed.
//
// Every bar gets 58 readings, all scale-free:
//  * the app's indicators: EMA 20/50/200 distances and slope, MACD and its histogram, Supertrend,
//    Parabolic SAR, the Ichimoku cloud and Tenkan-Kijun, ADX and +DI/-DI, Donchian 20/55, RSI,
//    Stochastic, Stochastic RSI, Williams %R, CCI, moves over 1, 4, 24, 72 and 168 bars, Bollinger
//    %b and width, MFI, OBV, CMF, volume against normal, VWAP distance, ATR and noise against
//    normal, and the candle's body and wicks;
//  * market structure: swing highs and lows (3 and 8 bars each side), higher highs and lows or
//    lower ones, the last break of a swing (BOS) and whether it turned the trend (CHoCH), and the
//    distance to the last swing high and low;
//  * Wyckoff: a range (60 bars that went nowhere) after a fall is accumulation, after a rise
//    distribution; out of a range, markup or markdown; and the events at the range's edges:
//    spring, upthrust, sign of strength or weakness (a close out of the range on high volume),
//    selling or buying climax (a 2.5-noise bar on heavy volume at the end of a move).
// One set of weights turns them into the move expected 1 to 8 bars ahead, in noise units (the
// bar-to-bar standard deviation over the last 100 bars, times the square root of the bars ahead).
//
// What the weights were measured to do, before the chart was built: 678 Binance USDT-M
// perpetuals (delisted ones included) on 1h, 4h and 1D bars, fitted on 2020-2023 with each
// timeframe counting the same, judged on 2024-2026, which played no part in fitting them:
//  * Direction 4 bars ahead was right 50.5% of the time on 1h bars, 50.6% on 4h and 51.8% on 1D;
//    the strongest tenth of the forecasts 51.7%, 53.5% and 54.4%. That is close to a coin toss.
//  * Traded (the strongest fiftieth among the 50 most traded coins, 5 at once, in at the close,
//    out after 4 bars, 0.13% costs a trade): +0.05% a trade on 1h bars, +0.11% on 4h and -0.33%
//    on 1D in 2024-2026, none of them clear of noise. Boosted trees on the same readings did no
//    better once longs and shorts were judged apart: what looked like profit was shorting coins
//    that fell with the market.
//  * The band held: 79-80% of closes 4 and 8 bars ahead landed inside it on each timeframe.
//  * Of the forecast's swings, the Wyckoff readings carry 22%, volatility 20%, trend 18%,
//    momentum 18%, volume 9%, structure 9% and the candle 5%.
// The chart shows its own record on the bars loaded too. Nothing here promises where price goes.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace cw::forecast {

inline constexpr int kAhead = 8;     // bars the line reaches ahead
inline constexpr int kJudge = 4;     // the forecast the chart's record and its calls are judged on
inline constexpr int kWarm = 250;    // bars of history before the first forecast
inline constexpr int kInputs = 58;

enum Phase : int8_t { NoPhase = 0, Accumulation = 1, Markup = 2, Distribution = 3, Markdown = 4 };
enum EventKind : int8_t { Spring = 1, Upthrust = 2, SignOfStrength = 3, SignOfWeakness = 4, SellingClimax = 5, BuyingClimax = 6 };

const char* phaseName(int phase);
const char* eventName(int kind);    // "Spring", "UT", "SOS", "SOW", "SC", "BC"
const char* eventWords(int kind);   // the event in plain words

struct Swing {
    size_t bar = 0;
    double price = 0;
    bool high = false;
    int label = 0;  // 1 higher high, 2 lower high, 3 higher low, 4 lower low, 0 the first of its side
};

struct Break {
    size_t from = 0;  // the swing that was broken
    size_t bar = 0;   // the close that broke it
    double level = 0;
    int dir = 0;        // +1 up through a swing high, -1 down through a swing low
    bool choch = false; // the first break against the previous one: a change of character
};

struct Event {
    size_t bar = 0;
    int kind = 0;
    double price = 0;
};

struct Part {
    std::string name;
    double value = 0;  // its share of the 4-bar forecast, noise units
};

struct Record {
    int n = 0, hits = 0, inBand = 0;   // forecasts 4 bars ahead answered on these bars
    int strongN = 0, strongHits = 0;   // the strong ones (the top fiftieth of 2020-2023)
};

struct Output {
    std::vector<int8_t> phase;    // per bar
    std::vector<float> z4;        // per bar: the 4-bar forecast, noise units (NaN warming up)
    std::vector<float> expect4;   // per bar: the close the forecast 4 bars earlier expected here
    std::vector<Swing> swings;    // swing highs and lows, 8 bars each side
    std::vector<Break> breaks;    // closes through the last swing (BOS / CHoCH)
    std::vector<Event> events;    // Wyckoff events, at most one of a kind per 10 bars
    // The forecast from the last closed bar.
    bool ok = false;
    size_t from = 0;
    double base = 0, sigma = 0;   // its close and the bar noise there (fraction of the price)
    std::array<double, kAhead> path{}, lo{}, hi{}, chance{}, z{};
    int strength = 0;   // 0 no clear lean, 1 a lean (top tenth), 2 strong (top fiftieth)
    int dir = 0;        // the 4-bar forecast's side
    double movePct = 0; // the expected move 4 bars ahead, %
    std::vector<Part> groups;  // Trend, Momentum, Volume, Volatility, Candle, Structure, Wyckoff
    std::vector<Part> top;     // the six readings that weigh most now
    int phaseNow = 0, trendNow = 0, lastBreak = 0;
    bool lastChoch = false;
    Record record;
    std::string verdict;
};

// forming: the last candle is still open (the forecast starts from the one before).
Output compute(const std::vector<Candle>& c, bool forming = false);

// The 58 readings, row-major (bar * kInputs + input), NaN where not known yet.
std::vector<double> readings(const std::vector<Candle>& c);

// +1 / -1 at a closed bar whose 4-bar forecast is strong, 0 elsewhere.
std::vector<double> callSeries(const Output& o);

// The reading's name for people ("RSI 14", "Wyckoff: markdown").
const char* inputLabel(int j);

}  // namespace cw::forecast
