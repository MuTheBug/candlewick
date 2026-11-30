// The chart: price pane plus one pane per separate-pane indicator, all
// sharing one time axis. Candles, volume, histograms and bands are drawn
// directly with the ImGui draw list (only the visible bars); indicator lines
// use ImPlot's line renderer.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "app/config.hpp"
#include "indicators/indicators.hpp"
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

class ChartView {
public:
    void draw(MarketData& md, ChartSettings& s, const std::vector<PriceLine>& lines,
              const std::vector<ChartMarker>& markers);
    void resetView() { needsInitialView_ = true; }
    double renkoBox() const { return renkoBox_; }

private:
    struct Ind {
        ind::Instance inst;
        ind::Output out;
        ind::Pane pane;
    };

    void rebuild(const MarketData& md, const ChartSettings& s);
    void drawMain(MarketData& md, ChartSettings& s, const std::vector<PriceLine>& lines,
                  const std::vector<ChartMarker>& markers, bool bottom);
    void drawPane(const MarketData& md, const Ind& ind, bool bottom);
    void drawLines(const ind::Output& out, size_t i0, size_t i1, int uid);
    void drawCrosshair(bool hoveredHere, bool bottom, bool pricePane);
    size_t indexAt(double t) const;
    // X-axis labels in Renko mode: brick index -> time the brick formed.
    static int indexTimeFormatter(double value, char* buf, int size, void* self);
    std::pair<size_t, size_t> visibleRange() const;

    // Cached derived data.
    uint64_t cacheVersion_ = 0;
    uint64_t cacheSeries_ = 0;
    ChartType cacheType_ = ChartType::Count;
    std::string cacheKey_;
    std::vector<Candle> disp_;
    std::vector<double> xs_, closes_;
    std::vector<double> times_;   // real time of each drawn element (bar open / brick completion)
    bool indexMode_ = false;      // Renko: x is the brick index, not time
    bool dateOnlyLabels_ = false; // Renko axis: show dates only when zoomed out
    double renkoBox_ = 0;
    std::string cacheRenkoKey_;
    double cacheFirstRawT_ = 0;
    std::vector<Ind> inds_;
    std::vector<double> shiftBuf_;

    // View state shared by all panes.
    double xMin_ = 0, xMax_ = 1;
    double tf_ = 60;
    bool needsInitialView_ = true;
    uint64_t viewSeries_ = 0;
    double lastBarT_ = 0;
    int priceDecimals_ = 2;
    char yFmt_[16] = "%.2f";
    std::vector<float> rowRatios_;

    // Crosshair.
    double hoverT_ = -1, nextHoverT_ = -1;
    long hoverIdx_ = -1;
};

}  // namespace cw
