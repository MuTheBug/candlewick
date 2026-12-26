// The chart: price pane plus one pane per separate-pane indicator, all
// sharing one x-axis (time, or brick number for Renko). Candles, volume,
// histograms, bands and Claude's drawings are drawn directly with the ImGui
// draw list (only what is visible); indicator lines use ImPlot.
//
// Navigation (TradingView-style):
//   drag chart            pan time (and price when auto-scale is off)
//   wheel / pinch         zoom time around the cursor
//   horizontal swipe,
//   Shift + wheel         pan time
//   wheel / drag on the
//   price axis            scale prices (switches auto-scale off)
//   double-click price
//   axis / "Auto" chip    auto-scale back on
//   double-click chart    reset the view
//   arrows, + / -, End    pan, zoom, jump to the latest bar
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "app/config.hpp"
#include "indicators/indicators.hpp"
#include "indicators/proof.hpp"
#include "indicators/compass.hpp"
#include "indicators/odds.hpp"
#include "indicators/forecast.hpp"
#include "indicators/pulse.hpp"
#include "indicators/tide.hpp"
#include "market/market_data.hpp"

namespace cw {

// Horizontal line on the price pane: position entry, stops, open orders.
struct PriceLine {
    double price = 0;
    uint32_t color = 0;
    std::string label;
};

// Trade marker (fill) drawn as a small arrow.
struct ChartMarker {
    double time = 0;
    double price = 0;
    bool buy = true;
};

// A past trade drawn like a position tool: entry, stop zone, target zone, exit.
struct ExampleTrade {
    bool isLong = true;
    double entryTime = 0, entryPrice = 0, stopLoss = 0, takeProfit = 0;
    double exitTime = 0, exitPrice = 0;  // 0 = unresolved
    int result = 0;                      // +1 target hit, -1 stop hit, 0 open
    bool valid = true;                   // false if it failed the candle check
    std::string label;
};

// Claude's drawings for the chart on screen.
struct StrategyOverlay {
    std::vector<ExampleTrade> trades;
    std::vector<std::pair<double, std::string>> levels;
    bool hasSetup = false, setupLong = true;
    double setupEntry = 0, setupStop = 0, setupTarget = 0;
    int highlight = -1;  // index into trades
};

class ChartView {
public:
    void draw(MarketData& md, ChartSettings& s, const std::vector<PriceLine>& lines,
              const std::vector<ChartMarker>& markers, const StrategyOverlay* overlay);
    void resetView() { needsInitialView_ = true; }
    // How the Odds chart's calls end (the Odds trader's setting): stop in day moves, rest after a loss.
    void setOddsExits(double stopMoves, double pauseHours) {
        oddsStop_ = stopMoves;
        oddsPause_ = pauseHours;
    }
    void goToLatest() { goLatest_ = true; }
    // Centers the view on a time window (unix seconds) on the next frame.
    void focusTime(double t0, double t1) {
        focusT0_ = t0;
        focusT1_ = t1;
    }
    double renkoBox() const { return renkoBox_; }
    // Volume in one equal-volume candle (0 unless the chart shows them).
    double barVolume() const { return barVolume_; }
    // Movement in one pulse candle (0 unless the chart shows them).
    double pulseUnit() const { return pulseUnit_; }
    std::pair<double, double> viewRange() const { return {xMin_, xMax_}; }

private:
    struct Ind {
        ind::Instance inst;
        ind::Output out;
        ind::Pane pane;
    };

    void rebuild(const MarketData& md, const ChartSettings& s);
    void handleInput(ChartSettings& s);
    void clampView();
    void drawMain(MarketData& md, ChartSettings& s, const std::vector<PriceLine>& lines,
                  const std::vector<ChartMarker>& markers, const StrategyOverlay* overlay, bool bottom);
    void drawPane(const Ind& ind, bool bottom);
    void drawLines(const ind::Output& out, size_t i0, size_t i1, int uid);
    void drawOverlay(const StrategyOverlay& o);
    // The Proof chart: trend tint, noise band and fair value under the candles
    // (`under`), graded signals, the cone and the verdict over them.
    void drawProof(bool under, size_t i0, size_t i1);
    // The Pulse chart: the forming candle's progress and what the candles say, bottom left.
    void drawPulse(const MarketData& md, size_t i0, size_t i1);
    // The Tide chart: the price as a line colored by the tide, where it turned and the
    // verdict (in the main pane), and the spectrum of time scales in a pane of its own.
    void drawTideLine(size_t i0, size_t i1, float halfW);
    void drawTideTurns(size_t i0, size_t i1);
    void drawTideSpectrum(bool bottom);
    // The Compass chart: each call's lane (green or red against its entry), the path through
    // the closes in the color of the call, pearls at the closes and the entry marks (`under`);
    // then the results, the call now and its record over them.
    void drawCompass(size_t i0, size_t i1, float halfW);
    void drawCompassMarks(size_t i0, size_t i1);
    // The Odds chart: where price could reach within a day of each bar (a glow, brightest
    // at the close, as wide as the typical day move), each call as a box from its target
    // (green) to its stop (red), and the reach ahead of the last bar; then each call's
    // chance and result, the call now and its record over them.
    void drawOdds(size_t i0, size_t i1, float halfW);
    void drawOddsMarks(size_t i0, size_t i1);
    // The Forecast chart: the Wyckoff phase as a strip along the bottom (`under` the candles);
    // then the swings (HH, HL, LH, LL), the breaks of a swing (BOS, CHoCH), the Wyckoff events,
    // the line each forecast drew 4 bars earlier, the line 1 to 8 bars ahead inside its band,
    // and the summary.
    void drawForecast(bool under, size_t i0, size_t i1);
    void drawCrosshair(bool hoveredHere, bool bottom, bool pricePane);
    void setupX(bool bottom);
    bool chip(const char* text, float right, float bottom, bool active);
    size_t indexAt(double x) const;
    double xOfTime(double t) const;
    std::pair<size_t, size_t> visibleRange() const;
    // X-axis labels in Renko mode: brick number -> time the brick formed.
    static int indexTimeFormatter(double value, char* buf, int size, void* self);

    // Cached derived data.
    uint64_t cacheVersion_ = 0;
    uint64_t cacheSeries_ = 0;
    ChartType cacheType_ = ChartType::Count;
    std::string cacheKey_;
    std::vector<Candle> disp_;
    std::vector<double> xs_, closes_;
    std::vector<double> times_;  // real time of each drawn element (bar open / brick completion)
    std::vector<Ind> inds_;
    std::vector<double> shiftBuf_;
    bool indexMode_ = false;      // Renko, equal-volume and pulse candles: x is the bar number, not time
    bool volumeMode_ = false;     // equal-volume candles
    bool pulseMode_ = false;      // pulse candles
    bool dateOnlyLabels_ = false; // Renko axis: dates only when zoomed out
    double renkoBox_ = 0;
    std::string renkoKey_;        // series + Renko settings the box was computed for
    double barVolume_ = 0;        // equal-volume candles: volume in one candle
    std::string volumeKey_;       // series + volume settings it was computed for
    double pulseUnit_ = 0;        // pulse candles: movement in one candle
    std::string pulseKey_;        // series + pulse size it was computed for
    double pulseSizeUsed_ = 0;    // the size it was computed with
    std::vector<pulse::Info> pulseInfo_;  // one per pulse candle in disp_
    pulse::Character pulseChar_;  // over the finished pulse candles
    pulse::Quality pulseQuality_;
    std::string pulseQualityKey_; // series, size and candle count the comparison is for
    double cacheFirstRawT_ = 0;
    proof::Output proof_;         // Proof chart, for the bars in disp_
    proof::Luck proofLuck_;       // the same rules on shuffled prices
    std::string proofLuckKey_;    // series and bar count the luck baseline is for
    tide::Output tide_;           // Tide chart, for the bars in disp_
    tide::Luck tideLuck_;         // the same chart on shuffled prices
    std::string tideLuckKey_;     // series and bar count the luck baseline is for
    compass::Output compass_;     // Compass chart, for the bars in disp_
    compass::Luck compassLuck_;   // the same calls on shuffled moves
    std::string compassLuckKey_;  // series and bar count the luck baseline is for
    double oddsStop_ = 0.75, oddsPause_ = 48;
    odds::Output odds_;           // Odds chart, for the bars in disp_
    forecast::Output forecast_;   // Forecast chart, for the bars in disp_
    std::string forecastKey_;     // series, bar count and last closed bar it was worked out for

    // View state shared by all panes.
    double xMin_ = 0, xMax_ = 1;
    double yMin_ = 0, yMax_ = 1;  // price range of the main pane
    double tf_ = 60;              // width of one slot in x units
    bool needsInitialView_ = true;
    bool goLatest_ = false;
    double focusT0_ = 0, focusT1_ = 0;
    uint64_t viewSeries_ = 0;
    double lastBarX_ = 0;
    int priceDecimals_ = 2;
    char yFmt_[16] = "%.2f";
    std::vector<float> rowRatios_;
    std::string rowsKey_;         // the layout rowRatios_ was set up for

    // Layer switches copied from the settings each frame.
    bool showGrid_ = true, showCrosshair_ = true, showLegend_ = true, showSummary_ = true;

    // Input state carried from the previous frame.
    bool anyHovered_ = false, mainHovered_ = false, priceAxisHovered_ = false;
    bool nextAnyHovered_ = false;
    bool axisDragging_ = false, priceDragging_ = false;
    float plotLeft_ = 0, plotTop_ = 0, plotW_ = 1, plotH_ = 1;

    // Crosshair.
    double hoverX_ = -1, nextHoverX_ = -1;
    long hoverIdx_ = -1;
};

}  // namespace cw
