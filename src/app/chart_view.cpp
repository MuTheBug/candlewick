#include "app/chart_view.hpp"

#include <imgui.h>
#include <implot.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

#include "app/theme.hpp"
#include "core/util.hpp"

namespace cw {

namespace {

constexpr ImPlotFlags kPlotFlags = ImPlotFlags_NoTitle | ImPlotFlags_NoLegend | ImPlotFlags_NoMouseText |
                                   ImPlotFlags_NoBoxSelect | ImPlotFlags_NoMenus;
constexpr ImU32 kClaude = IM_COL32(190, 150, 255, 255);

ImU32 withAlpha(ImU32 c, int a) { return (c & 0x00FFFFFFu) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT); }

void dashedH(ImDrawList* dl, float x0, float x1, float y, ImU32 col, float dash = 4, float gap = 4, float th = 1) {
    for (float x = x0; x < x1; x += dash + gap) dl->AddLine(ImVec2(x, y), ImVec2(std::min(x + dash, x1), y), col, th);
}

void dashedV(ImDrawList* dl, float x, float y0, float y1, ImU32 col, float dash = 4, float gap = 4) {
    for (float y = y0; y < y1; y += dash + gap) dl->AddLine(ImVec2(x, y), ImVec2(x, std::min(y + dash, y1)), col);
}

int compactFormatter(double value, char* buf, int size, void*) {
    double a = std::fabs(value);
    if (a >= 1e9) return std::snprintf(buf, size, "%.2fB", value / 1e9);
    if (a >= 1e6) return std::snprintf(buf, size, "%.2fM", value / 1e6);
    if (a >= 1e4) return std::snprintf(buf, size, "%.1fK", value / 1e3);
    if (a >= 100) return std::snprintf(buf, size, "%.0f", value);
    if (a >= 1) return std::snprintf(buf, size, "%.2f", value);
    if (a == 0) return std::snprintf(buf, size, "0");
    return std::snprintf(buf, size, "%.4g", value);
}

std::string valueText(double v) {
    if (!isNum(v)) return "-";
    double a = std::fabs(v);
    if (a >= 1e5) return fmtCompact(v);
    if (a >= 100) return fmt(v, 2);
    if (a >= 1) return fmt(v, 3);
    return fmt(v, 6);
}

// Draws text segments left to right.
struct TextRun {
    ImDrawList* dl;
    ImVec2 pos;
    void put(const std::string& s, ImU32 col) {
        dl->AddText(pos, col, s.c_str());
        pos.x += ImGui::CalcTextSize(s.c_str()).x;
    }
    void gap(float px = 10) { pos.x += px; }
};

// Shortens `s` with "..." so it fits in `maxW` pixels.
std::string fitText(const std::string& s, float maxW) {
    if (ImGui::CalcTextSize(s.c_str()).x <= maxW) return s;
    std::string t = s;
    while (!t.empty() && ImGui::CalcTextSize((t + "...").c_str()).x > maxW) t.pop_back();
    return t + "...";
}

void labelBox(ImDrawList* dl, ImVec2 at, const std::string& text, ImU32 bg, ImU32 fg) {
    ImVec2 ts = ImGui::CalcTextSize(text.c_str());
    dl->AddRectFilled(at, ImVec2(at.x + ts.x + 10, at.y + ts.y + 4), bg, 3);
    dl->AddText(ImVec2(at.x + 5, at.y + 2), fg, text.c_str());
}

}  // namespace

// ---------------------------------------------------------------------------
// Lookups
// ---------------------------------------------------------------------------

size_t ChartView::indexAt(double x) const {
    if (xs_.empty()) return 0;
    auto it = std::lower_bound(xs_.begin(), xs_.end(), x);
    if (it == xs_.end()) return xs_.size() - 1;
    size_t i = static_cast<size_t>(it - xs_.begin());
    if (i > 0 && std::fabs(xs_[i - 1] - x) < std::fabs(xs_[i] - x)) --i;
    return i;
}

double ChartView::xOfTime(double t) const {
    if (!indexMode_ || times_.empty()) return t;
    auto it = std::upper_bound(times_.begin(), times_.end(), t);
    if (it == times_.begin()) return xs_.front();
    return xs_[static_cast<size_t>(it - times_.begin()) - 1];
}

std::pair<size_t, size_t> ChartView::visibleRange() const {
    auto lo = std::lower_bound(xs_.begin(), xs_.end(), xMin_ - tf_);
    auto hi = std::upper_bound(xs_.begin(), xs_.end(), xMax_ + tf_);
    return {static_cast<size_t>(lo - xs_.begin()), static_cast<size_t>(hi - xs_.begin())};
}

int ChartView::indexTimeFormatter(double value, char* buf, int size, void* self) {
    const auto* v = static_cast<const ChartView*>(self);
    long i = std::lround(value);
    if (std::fabs(value - static_cast<double>(i)) > 0.01 || i < 0 || static_cast<size_t>(i) >= v->times_.size())
        return std::snprintf(buf, static_cast<size_t>(size), "%s", "");
    std::string t = fmtTime(v->times_[static_cast<size_t>(i)], ImPlot::GetStyle().UseLocalTime);
    // "MM-DD HH:MM", or just "MM-DD" when many days are on screen.
    return std::snprintf(buf, static_cast<size_t>(size), "%s", t.substr(5, v->dateOnlyLabels_ ? 5 : 11).c_str());
}

// ---------------------------------------------------------------------------
// Data
// ---------------------------------------------------------------------------

void ChartView::rebuild(const MarketData& md, const ChartSettings& s) {
    std::string renkoSettings = std::to_string(s.renkoUseAtr) + "/" + std::to_string(s.renkoAtrLength) + "/" +
                                std::to_string(s.renkoBox);
    std::string volumeSettings = std::to_string(s.volumeEqual) + "/" + std::to_string(s.volumeUseAverage) + "/" +
                                 std::to_string(s.volumePerCandle);
    std::string key = renkoSettings + "|" + volumeSettings + "|" + fmt(s.pulseSize, 2) + "|" + fmt(oddsStop_, 2) + "/" +
                      fmt(oddsPause_, 0) + "|";
    for (const auto& in : s.indicators) {
        key += in.id + ":" + std::to_string(in.color) + (in.visible ? "v" : "h");
        for (double p : in.params) key += "," + std::to_string(p);
        key += ";";
    }
    if (md.version() == cacheVersion_ && md.seriesId() == cacheSeries_ && s.type == cacheType_ && key == cacheKey_)
        return;

    const auto& c = md.candles();
    const bool sameSeries = md.seriesId() == cacheSeries_;
    const bool prepended = sameSeries && !c.empty() && cacheFirstRawT_ > 0 && c.front().t < cacheFirstRawT_;
    const bool wasIndex = indexMode_;
    const size_t oldCount = disp_.size();
    cacheVersion_ = md.version();
    cacheSeries_ = md.seriesId();
    cacheType_ = s.type;
    cacheKey_ = key;
    cacheFirstRawT_ = c.empty() ? 0 : c.front().t;

    volumeMode_ = s.type == ChartType::VolumeCandles && s.volumeEqual;
    pulseMode_ = s.type == ChartType::Pulse;
    indexMode_ = s.type == ChartType::Renko || volumeMode_ || pulseMode_;
    if (pulseMode_) {
        // The unit is fixed per symbol, timeframe and size, like the Renko box,
        // so the candles do not shift on every tick.
        std::string pk = std::to_string(md.seriesId()) + "|" + fmt(s.pulseSize, 2);
        if (pk != pulseKey_ || pulseUnit_ <= 0) {
            pulseUnit_ = 0;
            if (c.size() > 20) {
                std::vector<Candle> closed(c.begin(), c.end() - 1);  // skip the forming bar
                pulseUnit_ = pulse::unitFor(closed, s.pulseSize);
            }
            if (pulseUnit_ > 0) {
                pulseKey_ = pk;
                pulseSizeUsed_ = s.pulseSize;
                needsInitialView_ = true;
            }
        }
        // The last one is still filling up, like a forming candle.
        disp_ = pulseUnit_ > 0 ? pulse::build(c, pulseUnit_, nullptr, true, &pulseInfo_) : std::vector<Candle>{};
        if (disp_.empty()) pulseInfo_.clear();
        pulseChar_ = disp_.size() > 1 ? pulse::character(disp_, disp_.size() - 1) : pulse::Character{};
        // The comparison with ordinary candles: once per closed candle, not per tick.
        std::string qk = pk + "|" + std::to_string(c.size());
        if (pulseUnit_ > 0 && qk != pulseQualityKey_) {
            std::vector<Candle> closed(c.begin(), c.end() - 1);
            pulseQuality_ = pulse::quality(closed, pulseUnit_);
            pulseQualityKey_ = qk;
        }
    } else if (volumeMode_) {
        // Like the Renko box, the volume per candle is fixed per symbol,
        // timeframe and settings, so the candles do not shift on every tick.
        std::string vk = std::to_string(md.seriesId()) + "|" + volumeSettings;
        if (vk != volumeKey_ || barVolume_ <= 0) {
            double vol = 0;
            if (!s.volumeUseAverage && s.volumePerCandle > 0) {
                vol = s.volumePerCandle;
            } else if (c.size() > 20) {
                std::vector<Candle> closed(c.begin(), c.end() - 1);  // skip the forming bar
                vol = ind::averageCandleVolume(closed);
            }
            barVolume_ = vol > 0 ? vol : 0;
            if (barVolume_ > 0) {
                volumeKey_ = vk;
                needsInitialView_ = true;
            }
        }
        // The last one is still filling up, like a forming candle.
        disp_ = barVolume_ > 0 ? ind::volumeCandles(c, barVolume_, nullptr, true) : std::vector<Candle>{};
    } else if (indexMode_) {
        // The box is fixed per symbol, timeframe and settings. Recomputing it
        // from the live ATR on every tick would rebuild all the bricks and
        // make the chart jump around.
        std::string rk = std::to_string(md.seriesId()) + "|" + renkoSettings;
        if (rk != renkoKey_ || renkoBox_ <= 0) {
            double box = 0;
            if (!s.renkoUseAtr && s.renkoBox > 0) {
                box = s.renkoBox;
            } else if (c.size() > static_cast<size_t>(s.renkoAtrLength) + 2) {
                std::vector<Candle> closed(c.begin(), c.end() - 1);  // skip the forming bar
                box = ind::renkoAtrBox(closed, s.renkoAtrLength);
            }
            if (box > 0) {
                if (const Instrument* ins = md.currentInstrument(); ins && ins->tickSize > 0)
                    box = std::max(ins->tickSize, roundToStep(box, ins->tickSize));
                // A box far below the price would produce an unreadable wall of bricks.
                box = std::max(box, c.back().c * 0.0002);
                renkoBox_ = box;
                renkoKey_ = rk;
                needsInitialView_ = true;
            } else {
                renkoBox_ = 0;  // wait for enough history
            }
        }
        disp_ = renkoBox_ > 0 ? ind::renko(c, renkoBox_) : std::vector<Candle>{};
    } else {
        disp_ = s.type == ChartType::HeikinAshi ? ind::heikinAshi(c) : c;
    }
    if (s.type == ChartType::Proof) {
        proof_ = proof::compute(disp_);
        // The luck baseline runs the chart three more times; redo it when a bar closes or history loads.
        std::string lk = std::to_string(md.seriesId()) + "|" + std::to_string(disp_.size());
        if (lk != proofLuckKey_) {
            proofLuck_ = proof::luckBaseline(disp_);
            proofLuckKey_ = lk;
        }
    } else if (!proof_.fair.empty()) {
        proof_ = {};
        proofLuckKey_.clear();
    }
    if (s.type == ChartType::Tide && !disp_.empty()) {
        const double barSec = md.timeframe().seconds;
        tide_ = tide::compute(disp_, {}, barSec, disp_.back().t + barSec > nowSeconds());
        std::string lk = std::to_string(md.seriesId()) + "|" + std::to_string(disp_.size());
        if (lk != tideLuckKey_) {
            tideLuck_ = tide::luckBaseline(disp_);
            tideLuckKey_ = lk;
        }
    } else if (!tide_.strength.empty()) {
        tide_ = {};
        tideLuckKey_.clear();
    }
    if (s.type == ChartType::Compass && !disp_.empty()) {
        const double barSec = md.timeframe().seconds;
        compass::Settings cs;
        if (md.category() == Category::Spot) cs.fundingPct8h = 0;  // no funding on spot
        compass_ = compass::compute(disp_, barSec, cs, disp_.back().t + barSec > nowSeconds());
        // The luck check runs the chart six more times; redo it when a bar closes or history loads.
        std::string lk = std::to_string(md.seriesId()) + "|" + std::to_string(disp_.size());
        if (lk != compassLuckKey_) {
            compassLuck_ = compass::luckBaseline(disp_, barSec, cs);
            compassLuckKey_ = lk;
        }
    } else if (!compass_.reading.empty()) {
        compass_ = {};
        compassLuckKey_.clear();
    }
    if (s.type == ChartType::Odds && !disp_.empty()) {
        const double barSec = md.timeframe().seconds;
        odds::Settings os;
        if (md.category() == Category::Spot) os.fundingPct8h = 0;
        os.stopMoves = oddsStop_;
        os.pauseHours = oddsPause_;
        odds_ = odds::compute(disp_, barSec, os, disp_.back().t + barSec > nowSeconds());
    } else if (!odds_.move.empty()) {
        odds_ = {};
    }
    if (s.type == ChartType::Forecast && !disp_.empty()) {
        // It reads closed bars only: work it out again when one closes or history loads.
        const double barSec = md.timeframe().seconds;
        const bool forming = disp_.back().t + barSec > nowSeconds();
        const size_t lastClosed = forming && disp_.size() > 1 ? disp_.size() - 2 : disp_.size() - 1;
        std::string fk = std::to_string(md.seriesId()) + "|" + std::to_string(disp_.size()) + "|" + std::to_string(forming) + "|" +
                         fmt(disp_[lastClosed].c, 10) + "@" + fmt(disp_[lastClosed].t, 0);
        if (fk != forecastKey_) {
            forecast_ = forecast::compute(disp_, forming);
            forecastKey_ = fk;
        }
    } else if (!forecast_.phase.empty()) {
        forecast_ = {};
        forecastKey_.clear();
    }
    xs_.resize(disp_.size());
    times_.resize(disp_.size());
    closes_.resize(disp_.size());
    for (size_t i = 0; i < disp_.size(); ++i) {
        times_[i] = disp_[i].t;
        xs_[i] = indexMode_ ? static_cast<double>(i) : disp_[i].t;
        closes_[i] = disp_[i].c;
    }
    if (indexMode_ != wasIndex) {
        needsInitialView_ = true;  // the x units changed
    } else if (indexMode_ && prepended && disp_.size() > oldCount) {
        // Older history adds bricks at the front; keep the same bricks on screen.
        double d = static_cast<double>(disp_.size() - oldCount);
        xMin_ += d;
        xMax_ += d;
        lastBarX_ += d;
    }
    // Indicators follow what is drawn for Renko (bricks), equal-volume and pulse candles, the real candles otherwise.
    const std::vector<Candle>& src = indexMode_ ? disp_ : c;
    inds_.clear();
    for (const auto& in : s.indicators) {
        if (!in.visible) continue;
        const ind::IndicatorDef* def = ind::find(in.id);
        if (!def) continue;
        inds_.push_back({in, def->compute(src, in.params, in.color), def->pane});
    }
}

// ---------------------------------------------------------------------------
// Navigation
// ---------------------------------------------------------------------------

void ChartView::handleInput(ChartSettings& s) {
    ImGuiIO& io = ImGui::GetIO();
    const double span = xMax_ - xMin_;
    auto priceAt = [&](float py) { return yMax_ - (py - plotTop_) / std::max(1.0f, plotH_) * (yMax_ - yMin_); };
    auto timeAt = [&](float px) { return xMin_ + (px - plotLeft_) / std::max(1.0f, plotW_) * span; };
    auto zoomX = [&](double anchor, double factor) {
        double newSpan = std::clamp(span * factor, tf_ * 8, tf_ * 30000);
        double f = newSpan / span;
        xMin_ = anchor - (anchor - xMin_) * f;
        xMax_ = anchor + (xMax_ - anchor) * f;
    };

    // Price axis: wheel or drag scales prices and switches auto-scale off.
    if (priceAxisHovered_) {
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            s.autoScale = true;
            axisDragging_ = false;
            return;
        }
        if (io.MouseWheel != 0) {
            s.autoScale = false;
            double anchor = priceAt(io.MousePos.y);
            double f = std::pow(0.88, static_cast<double>(io.MouseWheel));
            yMin_ = anchor - (anchor - yMin_) * f;
            yMax_ = anchor + (yMax_ - anchor) * f;
        }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            axisDragging_ = true;
            s.autoScale = false;
        }
    }
    if (axisDragging_) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            axisDragging_ = false;
        } else if (io.MouseDelta.y != 0) {
            double mid = (yMin_ + yMax_) / 2;
            double half = (yMax_ - yMin_) / 2 * std::exp(static_cast<double>(io.MouseDelta.y) * 0.006);
            yMin_ = mid - half;
            yMax_ = mid + half;
        }
    }

    // Chart area. The wheel is handled here (ImPlot's own wheel zoom is off)
    // so touchpads, which send many small wheel steps, zoom smoothly.
    if (anyHovered_ && !priceAxisHovered_) {
        double wheel = io.MouseWheel, swipe = io.MouseWheelH;
        if (io.KeyShift && wheel != 0) {
            swipe += wheel;
            wheel = 0;
        }
        if (wheel != 0) zoomX(std::clamp(timeAt(io.MousePos.x), xMin_, xMax_), std::pow(0.88, wheel));
        if (swipe != 0) {
            double d = swipe * span * 0.05;
            xMin_ += d;
            xMax_ += d;
        }
        if (!s.autoScale && mainHovered_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) priceDragging_ = true;
        if (!io.WantTextInput && !io.KeyCtrl) {
            double step = (xMax_ - xMin_) * 0.1;
            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) xMin_ -= step, xMax_ -= step;
            if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) xMin_ += step, xMax_ += step;
            double mid = (xMin_ + xMax_) / 2;
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_Equal) ||
                ImGui::IsKeyPressed(ImGuiKey_KeypadAdd))
                zoomX(mid, 0.8);
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_Minus) ||
                ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract))
                zoomX(mid, 1.25);
            if (ImGui::IsKeyPressed(ImGuiKey_End)) goLatest_ = true;
            if (ImGui::IsKeyPressed(ImGuiKey_Home)) needsInitialView_ = true;
        }
    }
    // With auto-scale off, dragging the chart also moves it up and down.
    if (priceDragging_) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            priceDragging_ = false;
        } else if (io.MouseDelta.y != 0) {
            double d = io.MouseDelta.y / std::max(1.0f, plotH_) * (yMax_ - yMin_);
            yMin_ += d;
            yMax_ += d;
        }
    }
}

void ChartView::clampView() {
    if (xs_.empty()) return;
    double span = std::clamp(xMax_ - xMin_, tf_ * 8, tf_ * 30000);
    xMax_ = xMin_ + span;
    // Never let the bars leave the screen entirely.
    double maxMin = xs_.back() - tf_ * 5;
    double minMax = xs_.front() + tf_ * 5;
    if (xMin_ > maxMin) {
        xMin_ = maxMin;
        xMax_ = xMin_ + span;
    }
    if (xMax_ < minMax) {
        xMax_ = minMax;
        xMin_ = xMax_ - span;
    }
}

void ChartView::setupX(bool bottom) {
    ImPlotAxisFlags xf = ImPlotAxisFlags_NoMenus | ImPlotAxisFlags_NoHighlight | (bottom ? 0 : ImPlotAxisFlags_NoTickLabels) |
                         (showGrid_ ? 0 : ImPlotAxisFlags_NoGridLines);
    ImPlot::SetupAxis(ImAxis_X1, nullptr, xf);
    if (indexMode_) ImPlot::SetupAxisFormat(ImAxis_X1, indexTimeFormatter, this);
    else ImPlot::SetupAxisScale(ImAxis_X1, ImPlotScale_Time);
    ImPlot::SetupAxisLinks(ImAxis_X1, &xMin_, &xMax_);
    ImPlot::SetupAxisZoomConstraints(ImAxis_X1, tf_ * 8, tf_ * 30000);
}

bool ChartView::chip(const char* text, float right, float bottom, bool active) {
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImVec2 a(right - ts.x - 14, bottom - ts.y - 6), b(right, bottom);
    bool hover = ImGui::IsMouseHoveringRect(a, b);
    ImU32 bg = active ? withAlpha(theme::kAccent, hover ? 255 : 210) : IM_COL32(40, 47, 60, hover ? 255 : 215);
    dl->AddRectFilled(a, b, bg, 4);
    dl->AddText(ImVec2(a.x + 7, a.y + 3), active ? IM_COL32(12, 14, 18, 255) : theme::kText, text);
    if (hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------

void ChartView::draw(MarketData& md, ChartSettings& s, const std::vector<PriceLine>& lines,
                     const std::vector<ChartMarker>& markers, const StrategyOverlay* overlay) {
    if (const Instrument* ins = md.currentInstrument()) priceDecimals_ = decimalsOf(ins->tickSizeStr);
    else if (!md.candles().empty()) priceDecimals_ = md.candles().back().c < 1 ? 6 : (md.candles().back().c < 100 ? 4 : 2);
    std::snprintf(yFmt_, sizeof(yFmt_), "%%.%df", std::clamp(priceDecimals_, 0, 10));

    rebuild(md, s);
    tf_ = indexMode_ ? 1.0 : md.timeframe().seconds;

    ImVec2 avail = ImGui::GetContentRegionAvail();
    if (disp_.empty()) {
        std::string msg = md.error().empty() ? (md.loading() ? "Loading " + md.symbol() + " ..." : "No data yet")
                                             : md.error();
        if (pulseMode_ && md.candles().size() > 20)
            msg = "No pulse candles: the price has not moved in this history";
        else if (pulseMode_ && !md.candles().empty() && !md.loading() && md.error().empty())
            msg = "Pulse candles need a little more history";
        else if (volumeMode_ && md.candles().size() > 20)
            msg = "No volume reported for this market, so there are no volume candles";
        else if (indexMode_ && md.candles().size() > 20)
            msg = "No Renko bricks yet: price has not moved one box (" + fmt(renkoBox_, priceDecimals_) + ")";
        ImVec2 ts = ImGui::CalcTextSize(msg.c_str());
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (avail.x - ts.x) / 2,
                                   ImGui::GetCursorPosY() + avail.y / 2 - ts.y));
        ImGui::TextDisabled("%s", msg.c_str());
        return;
    }

    // View: initial window, follow the live bar, requests, user input.
    if (md.seriesId() != viewSeries_) {
        viewSeries_ = md.seriesId();
        needsInitialView_ = true;
        lastBarX_ = -1;
    }
    const double lastX = xs_.back();
    if (needsInitialView_) {
        // Compass calls last days to weeks: show about six weeks of them. Odds calls last hours
        // to days: about ten days.
        const double back = s.type == ChartType::Compass && !indexMode_
                                ? std::clamp(45 * 86400.0 / std::max(60, md.timeframe().seconds), 140.0, 1500.0)
                            : s.type == ChartType::Odds && !indexMode_
                                ? std::clamp(10 * 86400.0 / std::max(60, md.timeframe().seconds), 140.0, 1000.0)
                                : 140.0;
        xMin_ = lastX - tf_ * back;
        xMax_ = lastX + tf_ * 12;
        needsInitialView_ = false;
    } else if (lastBarX_ >= 0 && lastX > lastBarX_ && xMax_ >= lastBarX_) {
        // A new bar/brick appeared while the latest one was on screen: scroll with it.
        double d = lastX - lastBarX_;
        xMin_ += d;
        xMax_ += d;
    }
    lastBarX_ = lastX;
    if (goLatest_) {
        double d = lastX + tf_ * 12 - xMax_;
        xMin_ += d;
        xMax_ += d;
        goLatest_ = false;
    }
    if (focusT1_ > 0) {
        double a = xOfTime(focusT0_), b = xOfTime(focusT1_);
        if (b < a) std::swap(a, b);
        double pad = std::max(b - a, tf_ * 10) * 0.9 + tf_ * 8;
        xMin_ = a - pad;
        xMax_ = b + pad;
        focusT0_ = focusT1_ = 0;
    }
    handleInput(s);
    clampView();
    anyHovered_ = false;
    if (xMin_ < xs_.front() + tf_ * 10 && !md.historyExhausted() && !md.loading()) md.loadOlder();
    // Tide's record needs history: fetch older bars until there are a few thousand.
    const bool tide = s.type == ChartType::Tide && tide_.strength.size() == disp_.size();
    if (s.type == ChartType::Tide && md.candles().size() < 3000 && !md.historyExhausted() && !md.loading()) md.loadOlder();
    // Compass reads 30 days and judges each side by its calls before now: up to a year of bars.
    if ((s.type == ChartType::Compass || s.type == ChartType::Odds) && !md.historyExhausted() && !md.loading() &&
        static_cast<double>(md.candles().size()) < std::clamp(86400.0 / md.timeframe().seconds * 365, 3000.0, 12000.0))
        md.loadOlder();
    // The Forecast chart warms up on 250 bars and keeps a record: a year of bars, at least 1500.
    if (s.type == ChartType::Forecast && !md.historyExhausted() && !md.loading() &&
        static_cast<double>(md.candles().size()) < std::clamp(86400.0 / md.timeframe().seconds * 365, 1500.0, 6000.0))
        md.loadOlder();

    std::vector<const Ind*> panes;
    for (const auto& in : inds_)
        if (in.pane == ind::Pane::Separate) panes.push_back(&in);
    int rows = 1 + (tide ? 1 : 0) + static_cast<int>(panes.size());
    std::string rowsKey = std::to_string(rows) + (tide ? "t" : "");
    if (rowsKey != rowsKey_ || static_cast<int>(rowRatios_.size()) != rows) {
        rowsKey_ = rowsKey;
        rowRatios_.assign(static_cast<size_t>(rows), 1.0f);
        rowRatios_[0] = rows == 1 ? 1.0f : std::max(1.8f, 3.0f - 0.3f * (rows - 1));
        if (tide) {
            rowRatios_[0] = std::max(2.0f, 2.6f - 0.3f * static_cast<float>(panes.size()));
            rowRatios_[1] = 1.5f;
        }
    }

    ImPlot::GetStyle().UseLocalTime = s.localTime;
    showGrid_ = s.showGrid;
    showCrosshair_ = s.showCrosshair;
    showLegend_ = s.showLegend;
    showSummary_ = s.showSummary;
    hoverIdx_ = hoverX_ >= 0 ? static_cast<long>(indexAt(hoverX_)) : -1;
    if (ImPlot::BeginSubplots("##cw_chart", rows, 1, avail, ImPlotSubplotFlags_NoTitle | ImPlotSubplotFlags_NoMenus,
                              rowRatios_.data())) {
        drawMain(md, s, lines, markers, overlay, rows == 1);
        if (tide) drawTideSpectrum(panes.empty());
        for (size_t p = 0; p < panes.size(); ++p) drawPane(*panes[p], p + 1 == panes.size());
        ImPlot::EndSubplots();
    }
    hoverX_ = nextHoverX_;
    nextHoverX_ = -1;
}

void ChartView::drawLines(const ind::Output& out, size_t i0, size_t i1, int uid) {
    const size_t n = xs_.size();
    // Shaded bands first so lines sit on top.
    if (!out.bands.empty()) {
        ImPlot::PushPlotClipRect();
        ImDrawList* dl = ImPlot::GetPlotDrawList();
        for (const auto& b : out.bands) {
            const auto& la = out.lines[static_cast<size_t>(b.a)];
            const auto& lb = out.lines[static_cast<size_t>(b.b)];
            int shift = la.shift;
            long j0 = std::max<long>(0, static_cast<long>(i0) - std::abs(shift) - 2);
            long j1 = std::min<long>(static_cast<long>(n), static_cast<long>(i1) + std::abs(shift) + 2);
            // Between two step lines the band steps too: each bar's value holds until the next bar.
            const bool steps = la.draw == ind::Draw::Step && lb.draw == ind::Draw::Step;
            for (long j = j0; j + 1 < j1; ++j) {
                size_t a = static_cast<size_t>(j), z = a + 1;
                if (!isNum(la.v[a]) || !isNum(lb.v[a])) continue;
                if (!steps && (!isNum(la.v[z]) || !isNum(lb.v[z]))) continue;
                const double az = steps ? la.v[a] : la.v[z], bz = steps ? lb.v[a] : lb.v[z];
                double xa = xs_[a] + shift * tf_, xz = xs_[z] + shift * tf_;
                ImVec2 p1 = ImPlot::PlotToPixels(xa, la.v[a]), p2 = ImPlot::PlotToPixels(xz, az);
                ImVec2 p3 = ImPlot::PlotToPixels(xz, bz), p4 = ImPlot::PlotToPixels(xa, lb.v[a]);
                ImU32 col = la.v[a] >= lb.v[a] ? b.colorAbove : b.colorBelow;
                dl->AddQuadFilled(p1, p2, p3, p4, col);
            }
        }
        ImPlot::PopPlotClipRect();
    }

    float halfW = 0;
    {
        ImVec2 a = ImPlot::PlotToPixels(xMin_, 0), b = ImPlot::PlotToPixels(xMax_, 0);
        double pps = (b.x - a.x) / std::max(1e-9, xMax_ - xMin_);
        halfW = static_cast<float>(std::max(0.5, tf_ * pps * 0.36));
    }

    char label[48];
    for (size_t k = 0; k < out.lines.size(); ++k) {
        const auto& l = out.lines[k];
        if (l.hidden) continue;
        int shift = l.shift;
        size_t j0 = static_cast<size_t>(std::max<long>(0, static_cast<long>(i0) - std::abs(shift) - 2));
        size_t j1 = static_cast<size_t>(std::min<long>(static_cast<long>(n), static_cast<long>(i1) + std::abs(shift) + 2));
        if (j1 <= j0) continue;
        int count = static_cast<int>(j1 - j0);
        const double* xp = xs_.data() + j0;
        if (shift != 0) {
            shiftBuf_.resize(static_cast<size_t>(count));
            for (int q = 0; q < count; ++q) shiftBuf_[static_cast<size_t>(q)] = xs_[j0 + static_cast<size_t>(q)] + shift * tf_;
            xp = shiftBuf_.data();
        }
        std::snprintf(label, sizeof(label), "##l%d_%zu", uid, k);
        ImPlotSpec spec;
        spec.LineColor = theme::v4(l.color);
        spec.LineWeight = l.width;
        spec.Flags = ImPlotItemFlags_NoLegend | ImPlotItemFlags_NoFit;
        switch (l.draw) {
            case ind::Draw::Line: ImPlot::PlotLine(label, xp, l.v.data() + j0, count, spec); break;
            case ind::Draw::Step: {
                // Each bar's level holds until the next bar. A level that moves starts a new piece with
                // no vertical joint: a support zone that is replaced by a lower one is not a wall.
                ImPlot::PushPlotClipRect();
                ImDrawList* dl = ImPlot::GetPlotDrawList();
                for (int q = 0; q + 1 < count; ++q) {
                    const double v = l.v[j0 + static_cast<size_t>(q)];
                    if (!isNum(v)) continue;
                    dl->AddLine(ImPlot::PlotToPixels(xp[q], v), ImPlot::PlotToPixels(xp[q + 1], v), l.color, l.width);
                }
                ImPlot::PopPlotClipRect();
                break;
            }
            case ind::Draw::Dots:
                spec.Marker = ImPlotMarker_Circle;
                spec.MarkerSize = 2.0f;
                spec.MarkerFillColor = theme::v4(l.color);
                spec.MarkerLineColor = theme::v4(l.color);
                ImPlot::PlotScatter(label, xp, l.v.data() + j0, count, spec);
                break;
            case ind::Draw::Histogram: {
                ImPlot::PushPlotClipRect();
                ImDrawList* dl = ImPlot::GetPlotDrawList();
                float zeroY = ImPlot::PlotToPixels(0, 0).y;
                bool volumeLike = !l.sign.empty();
                for (size_t j = j0; j < j1; ++j) {
                    double v = l.v[j];
                    if (!isNum(v)) continue;
                    bool up = volumeLike ? l.sign[j] > 0 : v >= 0;
                    ImU32 col = withAlpha(up ? theme::kUp : theme::kDown, volumeLike ? 140 : 190);
                    float x = ImPlot::PlotToPixels(xp[j - j0], 0).x;
                    float y = ImPlot::PlotToPixels(0, v).y;
                    dl->AddRectFilled(ImVec2(x - halfW, std::min(y, zeroY)), ImVec2(x + halfW, std::max(y, zeroY) + 0.5f),
                                      col);
                }
                ImPlot::PopPlotClipRect();
                break;
            }
        }
    }

    // Drawings (chart patterns, Elliott counts): polylines over bar indices, named at their last
    // point; a wave count's numbers sit above its highs and below its lows.
    if (!out.paths.empty()) {
        ImPlot::PushPlotClipRect();
        ImDrawList* dl = ImPlot::GetPlotDrawList();
        for (const auto& p : out.paths) {
            if (p.bar.empty() || p.bar.size() != p.price.size()) continue;
            const auto [lo, hi] = std::minmax_element(p.bar.begin(), p.bar.end());
            if (*hi >= n || *hi + 2 < i0 || *lo > i1 + 2) continue;
            for (size_t k = 0; k + 1 < p.bar.size(); ++k) {
                const ImVec2 a = ImPlot::PlotToPixels(xs_[p.bar[k]], p.price[k]);
                const ImVec2 b = ImPlot::PlotToPixels(xs_[p.bar[k + 1]], p.price[k + 1]);
                if (!p.dashed) {
                    dl->AddLine(a, b, p.color, p.width);
                    continue;
                }
                const float len = std::hypot(b.x - a.x, b.y - a.y);
                for (float s = 0; s < len; s += 9.0f) {
                    const float e = std::min(len, s + 5.0f);
                    dl->AddLine(ImVec2(a.x + (b.x - a.x) * s / len, a.y + (b.y - a.y) * s / len),
                                ImVec2(a.x + (b.x - a.x) * e / len, a.y + (b.y - a.y) * e / len), p.color, p.width);
                }
            }
            const bool numbered = p.labels.size() == p.bar.size();
            float lineH = 0;
            if (numbered) {
                for (size_t k = 0; k < p.bar.size(); ++k) {
                    const std::string& t = p.labels[k];
                    if (t.empty()) continue;
                    const double nb = k > 0 ? p.price[k - 1] : k + 1 < p.price.size() ? p.price[k + 1] : p.price[k];
                    const bool high = p.price[k] >= nb;
                    const ImVec2 at = ImPlot::PlotToPixels(xs_[p.bar[k]], p.price[k]);
                    const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
                    lineH = ts.y;
                    dl->AddText(ImVec2(at.x - ts.x / 2, high ? at.y - ts.y - 2 : at.y + 2), p.color, t.c_str());
                }
            }
            if (!p.text.empty()) {
                const ImVec2 end = ImPlot::PlotToPixels(xs_[p.bar.back()], p.price.back());
                const ImVec2 first = ImPlot::PlotToPixels(xs_[p.bar.front()], p.price.front());
                const ImVec2 ts = ImGui::CalcTextSize(p.text.c_str());
                const float gap = 3 + lineH;  // past the last point's number, if any
                if (end.x - first.x >= 30.0f)  // named only when the pattern is wide enough to read
                    dl->AddText(ImVec2(end.x - ts.x, p.textAbove ? end.y - ts.y - gap : end.y + gap), p.color, p.text.c_str());
            }
        }
        ImPlot::PopPlotClipRect();
    }
}

void ChartView::drawCrosshair(bool hoveredHere, bool bottom, bool pricePane) {
    if (!showCrosshair_) return;
    ImPlot::PushPlotClipRect();
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    ImVec2 pos = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();
    if (hoverX_ >= 0) {
        float x = ImPlot::PlotToPixels(hoverX_, 0).x;
        dashedV(dl, x, pos.y, pos.y + size.y, theme::kCrosshair);
    }
    if (hoveredHere) {
        ImPlotPoint mp = ImPlot::GetPlotMousePos();
        float y = ImPlot::PlotToPixels(0, mp.y).y;
        dashedH(dl, pos.x, pos.x + size.x, y, theme::kCrosshair);
    }
    ImPlot::PopPlotClipRect();
    if (hoveredHere) {
        ImPlotPoint mp = ImPlot::GetPlotMousePos();
        std::string v = pricePane ? fmt(mp.y, priceDecimals_) : valueText(mp.y);
        ImPlot::TagY(mp.y, theme::v4(IM_COL32(70, 78, 92, 255)), "%s", v.c_str());
    }
    if (bottom && hoverX_ >= 0 && !times_.empty()) {
        std::string t = fmtTime(times_[indexAt(hoverX_)], ImPlot::GetStyle().UseLocalTime);
        ImPlot::TagX(hoverX_, theme::v4(IM_COL32(70, 78, 92, 255)), "%s", t.c_str());
    }
}

void ChartView::drawOverlay(const StrategyOverlay& o) {
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    ImVec2 plotPos = ImPlot::GetPlotPos(), plotSize = ImPlot::GetPlotSize();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double p) { return ImPlot::PlotToPixels(0, p, ImAxis_X1, ImAxis_Y1).y; };

    // Key levels. Labels are stacked so close levels do not overlap.
    std::vector<std::pair<float, size_t>> order;
    for (size_t i = 0; i < o.levels.size(); ++i) order.push_back({Y(o.levels[i].first), i});
    std::sort(order.begin(), order.end());
    float nextFree = -1e9f;
    const float lineH = ImGui::GetTextLineHeight() + 4;
    for (const auto& [y, i] : order) {
        const auto& [price, label] = o.levels[i];
        if (y < plotPos.y || y > plotPos.y + plotSize.y) continue;
        // Fade the levels while an example trade is selected so it stays readable.
        const bool dim = o.highlight >= 0;
        dashedH(dl, plotPos.x, plotPos.x + plotSize.x, y, withAlpha(kClaude, dim ? 70 : 170), 8, 5);
        std::string text = fitText(label, plotSize.x * 0.35f) + "  " + fmt(price, priceDecimals_);
        ImVec2 ts = ImGui::CalcTextSize(text.c_str());
        float lx = std::max(plotPos.x + 4, plotPos.x + plotSize.x - ts.x - 18);
        float ly = std::max(y - lineH - 1, nextFree);
        nextFree = ly + lineH + 1;
        labelBox(dl, ImVec2(lx, ly), text, IM_COL32(30, 24, 45, dim ? 90 : 225), withAlpha(kClaude, dim ? 110 : 255));
    }

    // Example trades, drawn like a position tool.
    for (size_t k = 0; k < o.trades.size(); ++k) {
        const ExampleTrade& t = o.trades[k];
        double xa = xOfTime(t.entryTime);
        double xb = t.exitTime > 0 ? xOfTime(t.exitTime) : xs_.back();
        if (xb < xa + tf_ * 2) xb = xa + tf_ * 2;
        if (xb < xMin_ - tf_ || xa > xMax_ + tf_) continue;
        bool hl = static_cast<int>(k) == o.highlight;
        int alpha = !t.valid ? 18 : hl ? 80 : 45;
        float x0 = X(xa), x1 = X(xb);
        float yE = Y(t.entryPrice), yS = Y(t.stopLoss), yT = Y(t.takeProfit);
        dl->AddRectFilled(ImVec2(x0, std::min(yE, yT)), ImVec2(x1, std::max(yE, yT)), withAlpha(theme::kUp, alpha));
        dl->AddRectFilled(ImVec2(x0, std::min(yE, yS)), ImVec2(x1, std::max(yE, yS)), withAlpha(theme::kDown, alpha));
        dl->AddLine(ImVec2(x0, yE), ImVec2(x1, yE), IM_COL32(235, 235, 245, t.valid ? 220 : 110), hl ? 2.0f : 1.2f);
        if (hl) dl->AddRect(ImVec2(x0, std::min(yS, yT)), ImVec2(x1, std::max(yS, yT)), kClaude, 0, 0, 2.0f);
        // Entry arrow.
        float sz = 6;
        if (t.isLong)
            dl->AddTriangleFilled(ImVec2(x0, yE + 2), ImVec2(x0 - sz, yE + 2 + sz * 1.6f), ImVec2(x0 + sz, yE + 2 + sz * 1.6f), kClaude);
        else
            dl->AddTriangleFilled(ImVec2(x0, yE - 2), ImVec2(x0 - sz, yE - 2 - sz * 1.6f), ImVec2(x0 + sz, yE - 2 - sz * 1.6f), kClaude);
        // Exit.
        if (t.exitPrice > 0) {
            float yX = Y(t.exitPrice);
            ImU32 col = t.result > 0 ? theme::kUp : t.result < 0 ? theme::kDown : theme::kText;
            dl->AddLine(ImVec2(x0, yE), ImVec2(x1, yX), withAlpha(col, 160), 1.0f);
            dl->AddCircleFilled(ImVec2(x1, yX), 4.5f, col);
            dl->AddCircle(ImVec2(x1, yX), 4.5f, IM_COL32(10, 12, 16, 255));
        }
        // Label above the box: in full when it fits (or is selected), else just "#n".
        std::string text = t.label;
        if (!hl && ImGui::CalcTextSize(text.c_str()).x > (x1 - x0) + 30) text = text.substr(0, text.find(' '));
        ImVec2 ts = ImGui::CalcTextSize(text.c_str());
        float top = std::min({yE, yS, yT});
        labelBox(dl, ImVec2(x0, top - ts.y - 7), text, hl ? kClaude : IM_COL32(30, 24, 45, 230),
                 hl ? IM_COL32(12, 14, 18, 255) : kClaude);
    }

    // The setup the strategy sees now, drawn to the right of the last bar.
    if (o.hasSetup && o.setupEntry > 0) {
        float x0 = std::max(plotPos.x, X(xs_.back()));
        float x1 = plotPos.x + plotSize.x;
        if (x0 < x1 - 10) {
            auto line = [&](double price, ImU32 col, const std::string& text) {
                if (price <= 0) return;
                float y = Y(price);
                dashedH(dl, x0, x1, y, col, 6, 4, 1.5f);
                labelBox(dl, ImVec2(x0 + 4, y - ImGui::GetTextLineHeight() - 5), text, IM_COL32(20, 24, 32, 220), col);
            };
            line(o.setupTarget, theme::kUp, "Target " + fmt(o.setupTarget, priceDecimals_));
            line(o.setupStop, theme::kDown, "Stop " + fmt(o.setupStop, priceDecimals_));
            line(o.setupEntry, kClaude,
                 std::string("Setup ") + (o.setupLong ? "LONG" : "SHORT") + " entry " + fmt(o.setupEntry, priceDecimals_));
        }
    }
}

void ChartView::drawProof(bool under, size_t i0, size_t i1) {
    const proof::Output& p = proof_;
    if (disp_.empty() || p.fair.size() != disp_.size()) return;
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    const ImVec2 pos = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();
    const float slot = std::max(1.0f, X(xMin_ + tf_) - X(xMin_));
    const ImU32 kNoise = IM_COL32(150, 160, 175, 255);
    if (under) {
        // Trend tint behind the bars: green while the state is up, red while down.
        for (size_t i = i0; i < i1; ++i) {
            if (!p.state[i]) continue;
            float x = X(xs_[i]);
            int a = 7 + static_cast<int>(20 * p.strength[i]);
            dl->AddRectFilled(ImVec2(x - slot / 2, pos.y), ImVec2(x + slot / 2, pos.y + size.y),
                              withAlpha(p.state[i] > 0 ? theme::kUp : theme::kDown, a));
        }
        // Noise band and fair value, colored by the state.
        for (size_t i = std::max<size_t>(i0, 1); i < i1; ++i) {
            if (!isNum(p.bandHi[i - 1]) || !isNum(p.bandHi[i])) continue;
            float xa = X(xs_[i - 1]), xb = X(xs_[i]);
            ImVec2 a(xa, Y(p.bandHi[i - 1])), b(xb, Y(p.bandHi[i])), c(xb, Y(p.bandLo[i])), d(xa, Y(p.bandLo[i - 1]));
            dl->AddQuadFilled(a, b, c, d, withAlpha(kNoise, 24));
            dl->AddLine(a, b, withAlpha(kNoise, 80));
            dl->AddLine(d, c, withAlpha(kNoise, 80));
            ImU32 col = p.state[i] > 0 ? theme::kUp : p.state[i] < 0 ? theme::kDown : kNoise;
            dl->AddLine(ImVec2(xa, Y(p.fair[i - 1])), ImVec2(xb, Y(p.fair[i])), col, 2.2f);
        }
        return;
    }

    // Signals: the best one per bar and direction. Strong ones are solid with
    // their past win rate; promising ones (some evidence, not enough) hollow.
    const proof::Signal* best[2] = {nullptr, nullptr};
    size_t bestBar = static_cast<size_t>(-1);
    auto flush = [&]() {
        for (const proof::Signal* g : best) {
            if (!g) continue;
            const Candle& k = disp_[g->bar];
            float x = X(xs_[g->bar]);
            bool L = g->dir > 0;
            float sz = g->strong ? 7.0f : 5.0f;
            float y = L ? Y(k.l) + 6 : Y(k.h) - 6;
            ImVec2 tip(x, y), b1(x - sz, L ? y + sz * 1.6f : y - sz * 1.6f), b2(x + sz, L ? y + sz * 1.6f : y - sz * 1.6f);
            ImU32 col = L ? theme::kUp : theme::kDown;
            bool forming = g->bar + 1 == disp_.size();
            if (g->strong && !forming) dl->AddTriangleFilled(tip, b1, b2, col);
            else dl->AddTriangle(tip, b1, b2, withAlpha(col, g->strong ? 255 : 170), 1.5f);
            if (g->strong) {
                std::string t = fmt(g->winRate * 100, 0) + "%";
                ImVec2 ts = ImGui::CalcTextSize(t.c_str());
                float ty = L ? b1.y + 2 : b1.y - ts.y - 2;
                dl->AddText(ImVec2(x - ts.x / 2, ty), col, t.c_str());
            }
        }
        best[0] = best[1] = nullptr;
    };
    for (const proof::Signal& g : p.signals) {
        if (g.bar < i0 || g.bar >= i1) continue;
        bool promising = g.samples >= 12 && g.t >= 1.0;
        if (!g.strong && !promising) continue;
        if (g.bar != bestBar) {
            flush();
            bestBar = g.bar;
        }
        const proof::Signal*& slotRef = best[g.dir > 0 ? 0 : 1];
        if (!slotRef || g.t > slotRef->t) slotRef = &g;
    }
    flush();

    // Cone: where price is likely to be over the next bars (50% and 90%).
    if (!p.coneMid.empty()) {
        double x0 = xs_.back(), px = disp_.back().c;
        double prevLo50 = px, prevHi50 = px, prevLo90 = px, prevHi90 = px, prevMid = px;
        double prevX = x0;
        for (size_t k = 0; k < p.coneMid.size(); ++k) {
            double x = x0 + tf_ * static_cast<double>(k + 1);
            float xa = X(prevX), xb = X(x);
            dl->AddQuadFilled(ImVec2(xa, Y(prevHi90)), ImVec2(xb, Y(p.cone90Hi[k])), ImVec2(xb, Y(p.cone90Lo[k])),
                              ImVec2(xa, Y(prevLo90)), withAlpha(theme::kAccent, 28));
            dl->AddQuadFilled(ImVec2(xa, Y(prevHi50)), ImVec2(xb, Y(p.cone50Hi[k])), ImVec2(xb, Y(p.cone50Lo[k])),
                              ImVec2(xa, Y(prevLo50)), withAlpha(theme::kAccent, 50));
            dl->AddLine(ImVec2(xa, Y(prevMid)), ImVec2(xb, Y(p.coneMid[k])), withAlpha(theme::kAccent, 200), 1.5f);
            prevX = x;
            prevLo50 = p.cone50Lo[k];
            prevHi50 = p.cone50Hi[k];
            prevLo90 = p.cone90Lo[k];
            prevHi90 = p.cone90Hi[k];
            prevMid = p.coneMid[k];
        }
    }

    // Verdict and the chart's own record, bottom left (the Show menu can hide it).
    if (!showSummary_) return;
    std::vector<std::pair<std::string, ImU32>> rows;
    rows.push_back({p.verdict, theme::kText});
    std::string rec;
    int done = p.ledger.signals - p.ledger.open;
    if (p.ledger.signals == 0) rec = "Record: no strong signal on these bars yet.";
    else
        rec = "Record of its strong signals here: " + std::to_string(done) + " finished, " +
              std::to_string(p.ledger.wins) + " won, " + (p.ledger.avgR >= 0 ? "+" : "") + fmt(p.ledger.avgR, 2) +
              "R on average" + (p.ledger.open ? ", " + std::to_string(p.ledger.open) + " still open." : ".");
    rows.push_back({rec, p.ledger.signals && p.ledger.avgR > 0 ? theme::kUp : theme::kTextDim});
    if (proofLuck_.runs > 0) {
        std::string luck = "On shuffled prices (where no pattern is real) the same rules gave " +
                           fmt(proofLuck_.strongPer1000, 1) + " strong signals per 1000 bars";
        if (proofLuck_.finished > 0)
            luck += ", " + std::string(proofLuck_.avgR >= 0 ? "+" : "") + fmt(proofLuck_.avgR, 2) + "R on average";
        luck += "; here " + fmt(1000.0 * p.ledger.signals / static_cast<double>(disp_.size()), 1) + ".";
        rows.push_back({luck, theme::kTextDim});
    }
    if (p.coneTests > 50)
        rows.push_back({"Cone: the 90% range held the price " + fmt(p.cone90Hit * 100, 0) + "% of the time on this chart, the 50% range " +
                            fmt(p.cone50Hit * 100, 0) + "%.",
                        theme::kTextDim});
    float lh = ImGui::GetTextLineHeightWithSpacing();
    float y = pos.y + size.y - 10 - lh * static_cast<float>(rows.size());
    float w = 0;
    for (const auto& r : rows) w = std::max(w, ImGui::CalcTextSize(r.first.c_str()).x);
    dl->AddRectFilled(ImVec2(pos.x + 6, y - 4), ImVec2(pos.x + 18 + w, y + lh * static_cast<float>(rows.size()) + 2),
                      IM_COL32(16, 19, 26, 205), 4);
    for (const auto& r : rows) {
        dl->AddText(ImVec2(pos.x + 12, y), r.second, r.first.c_str());
        y += lh;
    }
}

void ChartView::drawPulse(const MarketData& md, size_t i0, size_t i1) {
    if (disp_.empty() || pulseInfo_.size() != disp_.size()) return;
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    const ImVec2 pos = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();

    // The forming candle: how full it is. It closes when the bar reaches 100%.
    const size_t last = disp_.size() - 1;
    if (last >= i0 && last < i1) {
        const pulse::Info& in = pulseInfo_[last];
        const Candle& k = disp_[last];
        float x = X(xs_[last]);
        float slot = std::max(6.0f, X(xMin_ + tf_) - X(xMin_));
        float w = std::clamp(slot * 0.9f, 28.0f, 46.0f);
        float y = Y(k.l) + 8;
        double full = std::clamp(in.move, 0.0, 1.0);
        dl->AddRectFilled(ImVec2(x - w / 2, y), ImVec2(x + w / 2, y + 4), IM_COL32(60, 68, 84, 200), 2);
        dl->AddRectFilled(ImVec2(x - w / 2, y), ImVec2(x - w / 2 + w * static_cast<float>(full), y + 4), theme::kAccent, 2);
        std::string t = fmt(full * 100, 0) + "%";
        ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        if (showLegend_) dl->AddText(ImVec2(x - ts.x / 2, y + 6), theme::kTextDim, t.c_str());
    }

    // What the candles say, bottom left (the Show menu can hide it).
    if (!showSummary_) return;
    std::vector<std::pair<std::string, ImU32>> rows;
    rows.push_back({"Each candle holds the same movement: about " + fmt(pulse::unitPct(pulseUnit_), 2) + "% of the price, as much as " +
                        fmt(pulseSizeUsed_, 0) + " average " + std::string(md.timeframe().label) + " candles.",
                    theme::kText});
    rows.push_back({pulse::characterText(pulseChar_), pulseChar_.tendency ? theme::kAccent : theme::kTextDim});
    if (std::string q = pulse::qualityText(pulseQuality_); !q.empty()) rows.push_back({q, theme::kTextDim});
    rows.push_back({"Solid = moved one way, faint = back and forth, wide = took more volume than usual. They describe, not predict.",
                    theme::kTextDim});
    float lh = ImGui::GetTextLineHeightWithSpacing();
    float y = pos.y + size.y - 10 - lh * static_cast<float>(rows.size());
    float w = 0;
    for (const auto& r : rows) w = std::max(w, ImGui::CalcTextSize(r.first.c_str()).x);
    dl->AddRectFilled(ImVec2(pos.x + 6, y - 4), ImVec2(pos.x + 18 + w, y + lh * static_cast<float>(rows.size()) + 2),
                      IM_COL32(16, 19, 26, 205), 4);
    for (const auto& r : rows) {
        dl->AddText(ImVec2(pos.x + 12, y), r.second, r.first.c_str());
        y += lh;
    }
}

namespace {

// Tide colors: a spectrum cell no bigger than noise, and the line while the tide is slack.
constexpr ImU32 kTideNoise = IM_COL32(27, 33, 43, 255);
constexpr ImU32 kTideSlack = IM_COL32(138, 147, 163, 255);

ImU32 mix(ImU32 a, ImU32 b, float t) {
    auto ch = [&](int shift) {
        float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<ImU32>(std::lround(x + (y - x) * t)) << shift;
    };
    return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | (0xFFu << IM_COL32_A_SHIFT);
}

// Strength as a level: +-2 a tide (beyond the turn level), +-1 leaning, 0 slack; 9 while warming up.
int tideLevel(double s) {
    if (!std::isfinite(s)) return 9;
    return s >= 0.6 ? 2 : s >= 0.3 ? 1 : s <= -0.6 ? -2 : s <= -0.3 ? -1 : 0;
}

ImU32 tideLineColor(int lv) {
    switch (lv) {
        case 2: return theme::kUp;
        case 1: return mix(kTideSlack, theme::kUp, 0.6f);
        case -1: return mix(kTideSlack, theme::kDown, 0.6f);
        case -2: return theme::kDown;
        case 9: return IM_COL32(93, 102, 117, 255);
        default: return kTideSlack;
    }
}

// The move over a span in noise units, as a level: 0 noise, +-1 leaning, +-2 clear, +-3 very clear; 9 not measured.
int zLevel(double z) {
    if (!std::isfinite(z)) return 9;
    double a = std::fabs(z);
    int l = a >= 3 ? 3 : a >= 2 ? 2 : a >= 1 ? 1 : 0;
    return z < 0 ? -l : l;
}

ImU32 cellColor(int lv) {
    if (lv == 0 || lv == 9) return kTideNoise;
    float t = std::abs(lv) == 1 ? 0.32f : std::abs(lv) == 2 ? 0.68f : 1.0f;
    return mix(kTideNoise, lv > 0 ? theme::kUp : theme::kDown, t);
}

// Tide bars: the high-low pill and the close mark, by the bar's own move in noise units.
constexpr ImU32 kBarNoise = IM_COL32(53, 61, 74, 255);
constexpr ImU32 kCloseNoise = IM_COL32(174, 181, 194, 255);

ImU32 barColor(int lv) {
    if (lv == 9) return IM_COL32(34, 41, 53, 255);
    if (lv == 0) return kBarNoise;
    float t = std::abs(lv) == 1 ? 0.42f : std::abs(lv) == 2 ? 0.74f : 1.0f;
    return mix(kBarNoise, lv > 0 ? theme::kUp : theme::kDown, t);
}

ImU32 closeColor(int lv) {
    if (lv == 9) return IM_COL32(93, 102, 117, 255);
    if (lv == 0) return kCloseNoise;
    ImU32 c = lv > 0 ? theme::kUp : theme::kDown;
    return std::abs(lv) == 1 ? mix(kCloseNoise, c, 0.6f) : std::abs(lv) == 2 ? c : mix(c, IM_COL32(255, 255, 255, 255), 0.35f);
}

// How often noise alone moves at least this far either way.
std::string chanceText(double z) {
    double p = std::erfc(std::fabs(z) / std::sqrt(2.0));
    if (p >= 0.1) return fmt(p * 100, 0) + "% of the time";
    if (p < 1e-6) return "almost never";
    double inv = 1 / p, mag = std::pow(10.0, std::floor(std::log10(inv)) - 1);
    return "1 time in " + fmt(std::round(inv / mag) * mag, 0);
}

std::string signedPct(double v) { return std::string(v >= 0 ? "+" : "-") + fmt(std::fabs(v), 2) + "%"; }

// The verdict one sentence per line.
std::vector<std::string> sentences(const std::string& text) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start < text.size()) {
        size_t dot = text.find(". ", start);
        if (dot == std::string::npos) {
            out.push_back(text.substr(start));
            break;
        }
        out.push_back(text.substr(start, dot + 1 - start));
        start = dot + 2;
    }
    return out;
}

}  // namespace

void ChartView::drawTideLine(size_t i0, size_t i1, float halfW) {
    if (tide_.strength.size() != disp_.size() || i1 <= i0) return;
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    const float bottom = ImPlot::GetPlotPos().y + ImPlot::GetPlotSize().y;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    // Each segment ends on a bar and takes that bar's tide: a soft fill fading down from it,
    // then the line on top.
    const size_t from = std::max<size_t>(1, i0 > 0 ? i0 : 1);
    const size_t to = std::min(disp_.size(), i1 + 1);
    for (size_t i = from; i < to; ++i) {
        int lv = tideLevel(tide_.strength[i]);
        ImU32 col = tideLineColor(lv);
        ImVec2 a(X(xs_[i - 1]), Y(disp_[i - 1].c)), b(X(xs_[i]), Y(disp_[i].c));
        if (lv == 0 || lv == 9) continue;  // slack water: no fill
        ImU32 top = withAlpha(col, std::abs(lv) == 2 ? 60 : 30), clear = withAlpha(col, 0);
        dl->PrimReserve(6, 4);
        const auto v = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
        dl->PrimWriteIdx(v);
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(v + 1));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(v + 2));
        dl->PrimWriteIdx(v);
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(v + 2));
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(v + 3));
        dl->PrimWriteVtx(a, uv, top);
        dl->PrimWriteVtx(b, uv, top);
        dl->PrimWriteVtx(ImVec2(b.x, bottom), uv, clear);
        dl->PrimWriteVtx(ImVec2(a.x, bottom), uv, clear);
    }
    // Tide bars: each bar's high-low range as a pill, gray unless the bar's own move (from the previous close)
    // beat noise; then faint, solid or bright green or red, like the spectrum.
    const bool bars = tide_.bar.size() == disp_.size();
    const float w = std::clamp(halfW * 0.86f, 0.5f, 7.0f);
    const bool thin = w < 1.6f;
    auto barLevel = [&](size_t i) { return bars ? zLevel(tide_.bar[i]) : 9; };
    if (bars)
        for (size_t i = i0; i < to; ++i) {
            const Candle& c = disp_[i];
            float x = X(xs_[i]), yh = Y(c.h), yl = Y(c.l);
            if (yl - yh < 3) {  // a flat bar still shows
                float m = (yh + yl) / 2;
                yh = m - 1.5f;
                yl = m + 1.5f;
            }
            ImU32 col = barColor(barLevel(i));
            if (thin) dl->AddLine(ImVec2(x, yh), ImVec2(x, yl), col, std::max(1.0f, w * 2));
            else dl->AddRectFilled(ImVec2(x - w, yh), ImVec2(x + w, yl), col, std::min(w, 3.0f));
        }
    // The tide line through the closes.
    for (size_t i = from; i < to; ++i) {
        int lv = tideLevel(tide_.strength[i]);
        dl->AddLine(ImVec2(X(xs_[i - 1]), Y(disp_[i - 1].c)), ImVec2(X(xs_[i]), Y(disp_[i].c)), tideLineColor(lv),
                    std::abs(lv) == 2 ? 2.6f : 1.8f);
    }
    // Where each bar closed: a bright mark across the pill.
    if (bars && !thin)
        for (size_t i = i0; i < to; ++i) {
            float x = X(xs_[i]), y = Y(disp_[i].c), tw = w + 2.5f, th = std::clamp(halfW * 0.3f, 1.0f, 1.6f);
            dl->AddRectFilled(ImVec2(x - tw, y - th), ImVec2(x + tw, y + th), closeColor(barLevel(i)));
        }
}

namespace {

constexpr ImU32 kCompassNeutral = IM_COL32(128, 137, 152, 255);

ImU32 callColor(int side) { return side > 0 ? theme::kUp : side < 0 ? theme::kDown : kCompassNeutral; }

std::string pctText(double v, int d = 1) { return std::string(v >= 0 ? "+" : "-") + fmt(std::fabs(v), d) + "%"; }

// A triangle pointing up (LONG) or down (SHORT) with its tip at `tip`.
void callArrow(ImDrawList* dl, ImVec2 tip, int side, float size, ImU32 col) {
    float d = side > 0 ? 1.0f : -1.0f;
    ImVec2 a(tip.x - size, tip.y + d * size * 1.5f), b(tip.x + size, tip.y + d * size * 1.5f);
    dl->AddTriangleFilled(tip, a, b, col);
    dl->AddTriangle(tip, a, b, IM_COL32(10, 12, 16, 200), 1.0f);
}

}  // namespace

void ChartView::drawCompass(size_t i0, size_t i1, float halfW) {
    const size_t n = disp_.size();
    if (compass_.call.size() != n || n == 0 || i1 <= i0) return;
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    const size_t to = std::min(n, i1 + 1);
    const size_t from = i0 > 0 ? i0 - 1 : 0;

    // Each call's lane: between its entry and the closes, green where the call was ahead, red where behind.
    for (const auto& k : compass_.calls) {
        if (!k.shown) continue;
        const size_t end = k.open ? n - 1 : k.end;
        if (end < from || k.start >= to) continue;
        const float ye = Y(k.entry);
        // Plain triangles without anti-aliased edges, so neighbouring pieces meet without seams.
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        for (size_t j = std::max(k.start, from); j < std::min(end, to - 1); ++j) {
            ImVec2 a(X(xs_[j]), Y(disp_[j].c)), b(X(xs_[j + 1]), Y(disp_[j + 1].c));
            const double da = k.side * (disp_[j].c - k.entry), db = k.side * (disp_[j + 1].c - k.entry);
            auto quad = [&](ImVec2 p, ImVec2 q, bool ahead) {
                const ImU32 col = withAlpha(ahead ? theme::kUp : theme::kDown, 48);
                dl->PrimReserve(6, 4);
                const auto v = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
                for (int t : {0, 1, 2, 0, 2, 3}) dl->PrimWriteIdx(static_cast<ImDrawIdx>(v + t));
                dl->PrimWriteVtx(p, uv, col);
                dl->PrimWriteVtx(q, uv, col);
                dl->PrimWriteVtx(ImVec2(q.x, ye), uv, col);
                dl->PrimWriteVtx(ImVec2(p.x, ye), uv, col);
            };
            if ((da >= 0) == (db >= 0)) {
                quad(a, b, da >= 0);
            } else {
                float f = static_cast<float>(da / (da - db));  // where it crossed the entry
                ImVec2 m(a.x + (b.x - a.x) * f, ye);
                quad(a, m, da >= 0);
                quad(m, b, db >= 0);
            }
        }
        // The entry price across the call.
        float x0 = X(xs_[k.start]), x1 = X(xs_[end]);
        dashedH(dl, x0, x1, ye, withAlpha(callColor(k.side), 150), 5, 4, 1.2f);
    }

    // The path through the closes in the color of the call held after each close.
    for (size_t j = std::max<size_t>(1, from); j < to; ++j) {
        const int side = compass_.call[j - 1];
        dl->AddLine(ImVec2(X(xs_[j - 1]), Y(disp_[j - 1].c)), ImVec2(X(xs_[j]), Y(disp_[j].c)),
                    side == 0 ? withAlpha(kCompassNeutral, 150) : callColor(side), side == 0 ? 1.4f : 2.0f);
    }

    // Pearls: one per close, solid while a call is on, hollow and small while NEUTRAL.
    const float r = std::clamp(halfW * 0.85f, 1.0f, 5.0f);
    if (r >= 1.6f)
        for (size_t j = i0; j < to; ++j) {
            const int side = compass_.call[j];
            ImVec2 c(X(xs_[j]), Y(disp_[j].c));
            if (side == 0) {
                dl->AddCircleFilled(c, r * 0.8f, theme::kChartBg);
                dl->AddCircle(c, r * 0.8f, withAlpha(kCompassNeutral, 210), 0, 1.2f);
            } else {
                dl->AddCircleFilled(c, r, callColor(side));
            }
        }

    // Where each call was made: an arrow pointing its way, just past the pearl.
    const float as = std::clamp(halfW * 0.9f, 5.0f, 8.0f);
    for (const auto& k : compass_.calls) {
        if (!k.shown || k.start < i0 || k.start >= to) continue;
        ImVec2 c(X(xs_[k.start]), Y(disp_[k.start].c));
        float off = r + 3;
        callArrow(dl, ImVec2(c.x, k.side > 0 ? c.y + off : c.y - off), k.side, as, callColor(k.side));
    }
}

void ChartView::drawCompassMarks(size_t i0, size_t i1) {
    const size_t n = disp_.size();
    if (compass_.call.size() != n || n == 0) return;
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    const ImVec2 pos = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const compass::Call* hot = nullptr;

    // What each finished call made, at its exit; the open one at the last bar.
    float lastRight = -1e9f;
    for (const auto& k : compass_.calls) {
        if (!k.shown) continue;
        const size_t end = k.open ? n - 1 : k.end;
        if (end < i0 || end >= i1 + 1 || end >= n) continue;
        ImVec2 c(X(xs_[end]), Y(disp_[end].c));
        const bool won = k.pnlPct > 0;
        const ImU32 col = won ? theme::kUp : theme::kDown;
        std::string t = k.open ? std::string(compass::callWord(k.side)) + " " + pctText(k.pnlPct) : pctText(k.pnlPct);
        ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        // Above the path when the price ended above the entry, below otherwise.
        const bool above = disp_[end].c >= k.entry;
        ImVec2 a(c.x - ts.x / 2 - 4, above ? c.y - ts.y - 14 : c.y + 10);
        if (k.open) a.x = std::min(a.x, pos.x + size.x - ts.x - 12);
        if (!k.open) dl->AddRectFilled(ImVec2(c.x - 3, c.y - 3), ImVec2(c.x + 3, c.y + 3), col);  // where it ended
        if (a.x > lastRight + 4 || k.open) {
            ImVec2 b(a.x + ts.x + 8, a.y + ts.y + 4);
            dl->AddRectFilled(a, b, k.open ? withAlpha(callColor(k.side), 235) : IM_COL32(16, 19, 26, 225), 4);
            if (!k.open) dl->AddRect(a, b, withAlpha(col, 200), 4);
            dl->AddText(ImVec2(a.x + 4, a.y + 2), k.open ? IM_COL32(10, 12, 16, 255) : col, t.c_str());
            lastRight = b.x;
        }
        float dx = mouse.x - c.x, dy = mouse.y - c.y;
        if (dx * dx + dy * dy < 12 * 12) hot = &k;
    }
    for (const auto& k : compass_.calls) {
        if (!k.shown || k.start < i0 || k.start >= i1 || k.start >= n) continue;
        float dx = mouse.x - X(xs_[k.start]), dy = mouse.y - Y(disp_[k.start].c);
        if (dx * dx + dy * dy < 14 * 14) hot = &k;
    }
    // A call under the mouse: its bars and what it made, after costs.
    if (hot && ImPlot::IsPlotHovered()) {
        const compass::Call& k = *hot;
        const size_t end = k.open ? n - 1 : k.end;
        float x0 = X(xs_[k.start]), x1 = X(xs_[end]);
        dl->AddRectFilled(ImVec2(x0, pos.y), ImVec2(std::max(x1, x0 + 2), pos.y + size.y), withAlpha(callColor(k.side), 18));
        const bool local = ImPlot::GetStyle().UseLocalTime;
        std::string tip = std::string(compass::callWord(k.side)) + " call, made " + fmtTime(times_[k.start], local) +
                          " at " + fmt(k.entry, priceDecimals_) + "\n";
        if (k.open)
            tip += "Still on: " + pctText(k.pnlPct, 2) + " so far after costs (" +
                   compass::durationText(static_cast<double>(n - 1 - k.start) * tf_) + ").";
        else
            tip += "Ended " + fmtTime(times_[end], local) + " at " + fmt(k.exit, priceDecimals_) + ": " + pctText(k.pnlPct, 2) +
                   " after fees and funding (" + compass::durationText(static_cast<double>(end - k.start) * tf_) + ").";
        ImGui::SetTooltip("%s", tip.c_str());
    }

    // The call now, big, and its record, bottom left (the Show menu can hide it).
    if (!showSummary_) return;
    const compass::Output& o = compass_;
    ImFont* font = ImGui::GetFont();
    const float big = ImGui::GetFontSize() * 1.9f;
    const std::string word = compass::callWord(o.now);
    const std::string pctNow = o.now != 0 ? "  " + pctText(o.nowPct) : "";
    std::vector<std::pair<std::string, ImU32>> rows;
    if (o.now != 0)
        rows.push_back({"for " + compass::durationText(static_cast<double>(o.nowBars) * tf_) + ", since " +
                            fmt(o.calls.empty() ? 0.0 : disp_[n - 1 - o.nowBars].c, priceDecimals_),
                        theme::kTextDim});
    else if (!o.reason.empty())
        rows.push_back({o.reason, theme::kTextDim});
    const compass::Record& rec = o.record;
    if (rec.calls > 0)
        rows.push_back({"Its calls here: " + std::to_string(rec.calls) + ", " + fmt(100.0 * rec.wins / rec.calls, 0) +
                            "% won, " + pctText(rec.avgPct, 2) + " a call on average after costs",
                        rec.avgPct > 0 ? theme::kText : theme::kWarn});
    else
        rows.push_back({"No call has finished here yet.", theme::kTextDim});
    if (rec.calls > 0)
        rows.push_back({"Following them " + pctText(o.followPct) + " (worst drop " + fmt(o.followDrop, 0) + "%), holding " +
                            pctText(o.holdPct) + " (worst drop " + fmt(o.holdDrop, 0) + "%)",
                        theme::kTextDim});
    if (compassLuck_.runs > 0 && compassLuck_.calls > 0)
        rows.push_back({"Same rules on shuffled prices, where no trend is real: " + pctText(compassLuck_.avgPct, 2) + " a call",
                        theme::kTextDim});
    rows.push_back({std::string("LONG ") + (o.longOn ? "on" : "off") + ", SHORT " + (o.shortOn ? "on" : "off") +
                        ": a side only calls while its own past calls here paid.",
                    theme::kTextDim});
    const float lh = ImGui::GetTextLineHeightWithSpacing();
    const ImVec2 bigSize = font->CalcTextSizeA(big, FLT_MAX, 0, (word + pctNow).c_str());
    float w = bigSize.x + big * 0.9f;
    for (const auto& r : rows) w = std::max(w, ImGui::CalcTextSize(r.first.c_str()).x);
    const float hgt = bigSize.y + 4 + lh * static_cast<float>(rows.size());
    float y = pos.y + size.y - 10 - hgt;
    ImVec2 b0(pos.x + 6, y - 6), b1(pos.x + 20 + w, y + hgt + 2);
    // Under the mouse it fades, so the chart behind it shows.
    const bool faded = mouse.x >= b0.x && mouse.x <= b1.x && mouse.y >= b0.y && mouse.y <= b1.y;
    auto fade = [&](ImU32 c) { return faded ? withAlpha(c, 70) : c; };
    dl->AddRectFilled(b0, b1, IM_COL32(16, 19, 26, faded ? 40 : 215), 5);
    const ImU32 col = fade(callColor(o.now));
    float x = pos.x + 12;
    if (o.now != 0) {
        callArrow(dl, ImVec2(x + big * 0.32f, o.now > 0 ? y + big * 0.18f : y + big * 0.82f), o.now, big * 0.3f, col);
    } else {
        dl->AddRectFilled(ImVec2(x + big * 0.1f, y + big * 0.32f), ImVec2(x + big * 0.54f, y + big * 0.68f), col, 2);
    }
    x += big * 0.8f;
    dl->AddText(font, big, ImVec2(x, y), col, word.c_str());
    if (!pctNow.empty()) {
        float wx = font->CalcTextSizeA(big, FLT_MAX, 0, word.c_str()).x;
        dl->AddText(font, big, ImVec2(x + wx, y), fade(o.nowPct >= 0 ? theme::kUp : theme::kDown), pctNow.c_str());
    }
    y += bigSize.y + 4;
    for (const auto& r : rows) {
        dl->AddText(ImVec2(pos.x + 12, y), fade(r.second), r.first.c_str());
        y += lh;
    }
}

namespace {

constexpr ImU32 kReach = IM_COL32(150, 185, 255, 255);

// The chance that price touches a level `d` day moves away within a day (a random walk's
// touch chance: twice the chance of ending beyond it).
double touchChance(double d) { return std::erfc(std::fabs(d) / std::sqrt(2.0)); }

// How bright the reach is where price touches a level with this chance: the likely levels
// glow, the long shots fade out (a cube keeps the glow about as wide as the calls' targets).
int reachAlpha(double chance, float strength) { return static_cast<int>(strength * 175 * chance * chance * chance); }

// A column of reach around `close`: as bright as the chance price touches each level within the
// horizon `m` is the move for (log units).
void reachColumn(ImDrawList* dl, float xl, float xr, double close, double m, float strength) {
    static constexpr double kSteps[] = {0, 0.05, 0.12, 0.2, 0.3, 0.42, 0.56, 0.72, 0.9, 1.15, 1.5};
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    for (size_t k = 0; k + 1 < std::size(kSteps); ++k) {
        const int a0 = reachAlpha(touchChance(kSteps[k]), strength);
        const int a1 = reachAlpha(touchChance(kSteps[k + 1]), strength);
        const ImU32 c0 = withAlpha(kReach, a0), c1 = withAlpha(kReach, a1);
        const float yUp0 = Y(close * std::exp(kSteps[k] * m)), yUp1 = Y(close * std::exp(kSteps[k + 1] * m));
        const float yDn0 = Y(close * std::exp(-kSteps[k] * m)), yDn1 = Y(close * std::exp(-kSteps[k + 1] * m));
        dl->AddRectFilledMultiColor(ImVec2(xl, yUp1), ImVec2(xr, yUp0), c1, c1, c0, c0);
        dl->AddRectFilledMultiColor(ImVec2(xl, yDn0), ImVec2(xr, yDn1), c0, c0, c1, c1);
    }
}

// A tick in a circle (kept), a cross (broken) or a dash (ended unanswered).
void resultBadge(ImDrawList* dl, ImVec2 c, int result, float r) {
    const ImU32 col = result > 0 ? theme::kUp : result < 0 ? theme::kDown : IM_COL32(128, 137, 152, 255);
    dl->AddCircleFilled(c, r, col);
    const ImU32 ink = IM_COL32(12, 14, 18, 255);
    const float t = std::max(1.5f, r * 0.28f);
    if (result > 0) {
        dl->AddLine(ImVec2(c.x - r * 0.5f, c.y), ImVec2(c.x - r * 0.12f, c.y + r * 0.4f), ink, t);
        dl->AddLine(ImVec2(c.x - r * 0.12f, c.y + r * 0.4f), ImVec2(c.x + r * 0.52f, c.y - r * 0.42f), ink, t);
    } else if (result < 0) {
        dl->AddLine(ImVec2(c.x - r * 0.42f, c.y - r * 0.42f), ImVec2(c.x + r * 0.42f, c.y + r * 0.42f), ink, t);
        dl->AddLine(ImVec2(c.x - r * 0.42f, c.y + r * 0.42f), ImVec2(c.x + r * 0.42f, c.y - r * 0.42f), ink, t);
    } else {
        dl->AddLine(ImVec2(c.x - r * 0.45f, c.y), ImVec2(c.x + r * 0.45f, c.y), ink, t);
    }
}

}  // namespace

void ChartView::drawOdds(size_t i0, size_t i1, float halfW) {
    const size_t n = disp_.size();
    if (odds_.move.size() != n || n == 0 || i1 <= i0) return;
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    const ImVec2 pos = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();
    const size_t to = std::min(n, i1 + 1);
    const size_t from = i0 > 0 ? i0 - 1 : 0;
    const float half = halfW / 0.72f;  // half the bar spacing

    // Each call: green from the entry to its target, red (fainter) from the entry to its stop.
    for (const auto& k : odds_.calls) {
        if (!k.shown) continue;
        const size_t end = k.open ? n - 1 : k.end;
        if (end < from || k.start >= to) continue;
        const float x0 = X(xs_[k.start]), x1 = k.open ? pos.x + size.x : X(xs_[end]);
        const float ye = Y(k.entry), yt = Y(k.target), ys = Y(k.stop);
        dl->AddRectFilled(ImVec2(x0, std::min(ye, yt)), ImVec2(x1, std::max(ye, yt)), withAlpha(theme::kUp, k.open ? 60 : 42));
        dl->AddRectFilled(ImVec2(x0, std::min(ye, ys)), ImVec2(x1, std::max(ye, ys)), withAlpha(theme::kDown, k.open ? 26 : 16));
        dl->AddLine(ImVec2(x0, yt), ImVec2(x1, yt), withAlpha(theme::kUp, 235), 2.2f);
        dl->AddLine(ImVec2(x0, ys), ImVec2(x1, ys), withAlpha(theme::kDown, 190), 1.3f);
        dashedH(dl, x0, x1, ye, withAlpha(kReach, 130), 4, 4, 1.0f);
    }

    // The reach: around each close, as bright as the chance price touches that level within a day.
    // Each column runs from halfway to the bar before to halfway to the next, so they meet edge to edge.
    for (size_t j = from; j < to; ++j) {
        const double m = odds_.move[j];
        if (!std::isfinite(m) || m <= 0) continue;
        const float xc = X(xs_[j]);
        const float xl = j > 0 ? std::floor((X(xs_[j - 1]) + xc) / 2) : xc - half;
        const float xr = j + 1 < n ? std::floor((xc + X(xs_[j + 1])) / 2) : xc + half;
        reachColumn(dl, xl, xr, disp_[j].c, m, 1.0f);
    }
    // Ahead of the last bar: where price could reach by then, widening with time.
    const double mLast = odds_.move[n - 1];
    if (std::isfinite(mLast) && mLast > 0 && !indexMode_) {
        const double perDay = 86400.0 / std::max(60.0, tf_);
        for (int j = 1; j <= 48; ++j) {
            const float xc = X(xs_[n - 1] + tf_ * j);
            if (xc - half > pos.x + size.x) break;
            reachColumn(dl, std::floor(xc - half), std::floor(xc + half), disp_[n - 1].c, mLast * std::sqrt(j / perDay), 0.6f);
        }
    }
    // The close itself: a bright ember on each bar.
    const float ew = std::max(1.0f, half * 0.7f);
    for (size_t j = std::max(i0, from); j < to; ++j) {
        const float xc = X(xs_[j]), yc = Y(disp_[j].c);
        dl->AddRectFilled(ImVec2(xc - ew, yc - 1.2f), ImVec2(xc + ew, yc + 1.2f), IM_COL32(236, 243, 255, 255), 1.0f);
    }
}

void ChartView::drawOddsMarks(size_t i0, size_t i1) {
    const size_t n = disp_.size();
    if (odds_.move.size() != n || n == 0) return;
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    const ImVec2 pos = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const odds::Call* hot = nullptr;
    const float r = 7.0f;

    for (const auto& k : odds_.calls) {
        if (!k.shown) continue;
        const size_t end = k.open ? n - 1 : k.end;
        if (end < i0 || k.start > i1 || k.start >= n) continue;
        // Its chance, where it was made, on the stop side of the entry (the target side stays clear).
        const float x0 = X(xs_[k.start]), ye = Y(k.entry);
        const std::string ch = fmt(std::floor(k.chance * 100), 0) + "%";
        const ImVec2 ts = ImGui::CalcTextSize(ch.c_str());
        const ImVec2 a(x0 + 2, k.side < 0 ? ye - ts.y - 6 : ye + 4);
        dl->AddRectFilled(a, ImVec2(a.x + ts.x + 8, a.y + ts.y + 2), withAlpha(k.side > 0 ? theme::kUp : theme::kDown, 225), 3);
        dl->AddText(ImVec2(a.x + 4, a.y + 1), IM_COL32(12, 14, 18, 255), ch.c_str());
        // How it ended: at the target, at the stop or at the last close.
        if (!k.open) {
            const ImVec2 c(X(xs_[end]), Y(k.exit));
            resultBadge(dl, c, k.result, r);
            const float dx = mouse.x - c.x, dy = mouse.y - c.y;
            if (dx * dx + dy * dy < 12 * 12) hot = &k;
        }
        const float dx = mouse.x - (a.x + ts.x / 2), dy = mouse.y - (a.y + ts.y / 2);
        if (dx * dx + dy * dy < 14 * 14) hot = &k;
        if (mouse.x >= x0 && mouse.x <= (k.open ? pos.x + size.x : X(xs_[end])) &&
            mouse.y >= std::min(Y(k.target), Y(k.stop)) && mouse.y <= std::max(Y(k.target), Y(k.stop)) && !hot)
            hot = &k;
    }
    // The call open now: its word and chance at the right edge, by its target.
    if (odds_.now != 0 && odds_.nowCall >= 0) {
        const odds::Call& k = odds_.calls[static_cast<size_t>(odds_.nowCall)];
        const std::string t = odds::callText(k.side, k.chance);
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        const float yt = Y(k.target);
        const ImVec2 a(pos.x + size.x - ts.x - 18, k.side < 0 ? yt + 4 : yt - ts.y - 8);
        dl->AddRectFilled(a, ImVec2(a.x + ts.x + 10, a.y + ts.y + 4), withAlpha(k.side > 0 ? theme::kUp : theme::kDown, 240), 4);
        dl->AddText(ImVec2(a.x + 5, a.y + 2), IM_COL32(12, 14, 18, 255), t.c_str());
    }
    if (hot && ImPlot::IsPlotHovered()) {
        const odds::Call& k = *hot;
        const size_t end = k.open ? n - 1 : k.end;
        const bool local = ImPlot::GetStyle().UseLocalTime;
        auto away = [&](double p) { return pctText((p / k.entry - 1) * 100, 1); };
        std::string tip = odds::callText(k.side, k.chance) + " call, made " + fmtTime(times_[k.start], local) + " at " +
                          fmt(k.entry, priceDecimals_) + "\n" + "Target " + fmt(k.target, priceDecimals_) + " (" +
                          away(k.target) + ") before the stop " + fmt(k.stop, priceDecimals_) + " (" + away(k.stop) + ")\n";
        const std::string took = compass::durationText(static_cast<double>(end - k.start) * tf_);
        if (k.open)
            tip += "Waiting: " + took + " so far, " + pctText(k.pnlPct, 2) + " now after costs.";
        else if (k.result > 0)
            tip += "Came true in " + took + ": " + pctText(k.pnlPct, 2) + " after fees.";
        else if (k.result < 0)
            tip += "Broken: the stop came first, after " + took + ": " + pctText(k.pnlPct, 2) + " after fees.";
        else
            tip += "Neither in " + took + ": ended at " + fmt(k.exit, priceDecimals_) + ", " + pctText(k.pnlPct, 2) + ".";
        ImGui::SetTooltip("%s", tip.c_str());
    }

    // The call now, big, and its record, bottom left (the Show menu can hide it).
    if (!showSummary_) return;
    const odds::Output& o = odds_;
    ImFont* font = ImGui::GetFont();
    const float big = ImGui::GetFontSize() * 1.9f;
    std::vector<std::pair<std::string, ImU32>> rows;
    if (o.now != 0 && o.nowCall >= 0) {
        const odds::Call& k = o.calls[static_cast<size_t>(o.nowCall)];
        rows.push_back({"Target " + fmt(k.target, priceDecimals_) + " before stop " + fmt(k.stop, priceDecimals_) + ". " +
                            o.reason,
                        theme::kTextDim});
    } else if (!o.reason.empty()) {
        rows.push_back({o.reason, theme::kTextDim});
    }
    const odds::Record& rec = o.record;
    if (rec.calls > 0)
        rows.push_back({"Its calls here: " + std::to_string(rec.calls) + ", came true " + std::to_string(rec.kept) + " (" +
                            fmt(100.0 * rec.kept / rec.calls, 0) + "%), " + pctText(rec.avgPct, 2) + " a call after costs",
                        rec.avgPct > 0 ? theme::kText : theme::kWarn});
    else
        rows.push_back({"No call has been answered here yet.", theme::kTextDim});
    if (o.chanceAllShort >= 0 && o.chanceAllLong >= 0)
        rows.push_back({"The same call at every bar came true " + fmt(o.chanceAllShort * 100, 0) + "% (SHORT), " +
                            fmt(o.chanceAllLong * 100, 0) + "% (LONG): that much is chance.",
                        theme::kTextDim});
    rows.push_back({std::string("LONG ") + (o.longOn ? "on" : "off") + ", SHORT " + (o.shortOn ? "on" : "off") +
                        ": a side only calls while its own past calls here paid.",
                    theme::kTextDim});
    const std::string word = o.verdict;
    const float lh = ImGui::GetTextLineHeightWithSpacing();
    const ImVec2 bigSize = font->CalcTextSizeA(big, FLT_MAX, 0, word.c_str());
    float w = bigSize.x;
    for (const auto& row : rows) w = std::max(w, ImGui::CalcTextSize(row.first.c_str()).x);
    const float hgt = bigSize.y + 4 + lh * static_cast<float>(rows.size());
    float y = pos.y + size.y - 10 - hgt;
    ImVec2 b0(pos.x + 6, y - 6), b1(pos.x + 20 + w, y + hgt + 2);
    const bool faded = mouse.x >= b0.x && mouse.x <= b1.x && mouse.y >= b0.y && mouse.y <= b1.y;
    auto fade = [&](ImU32 c) { return faded ? withAlpha(c, 70) : c; };
    dl->AddRectFilled(b0, b1, IM_COL32(16, 19, 26, faded ? 40 : 215), 5);
    dl->AddText(font, big, ImVec2(pos.x + 12, y), fade(callColor(o.now)), word.c_str());
    y += bigSize.y + 4;
    for (const auto& row : rows) {
        dl->AddText(ImVec2(pos.x + 12, y), fade(row.second), row.first.c_str());
        y += lh;
    }
}

namespace {

ImU32 phaseColor(int p) {
    switch (p) {
        case forecast::Accumulation: return IM_COL32(80, 160, 255, 255);
        case forecast::Markup: return theme::kUp;
        case forecast::Distribution: return IM_COL32(245, 170, 60, 255);
        case forecast::Markdown: return theme::kDown;
        default: return IM_COL32(120, 128, 140, 255);
    }
}

const char* swingWord(int label) {
    switch (label) {
        case 1: return "HH";
        case 2: return "LH";
        case 3: return "HL";
        case 4: return "LL";
        default: return "";
    }
}

void dashedSeg(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float dash, float gap, float th) {
    const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
    if (len < 1) return;
    const float ux = dx / len, uy = dy / len;
    for (float d = 0; d < len; d += dash + gap) {
        const float e = std::min(len, d + dash);
        dl->AddLine(ImVec2(a.x + ux * d, a.y + uy * d), ImVec2(a.x + ux * e, a.y + uy * e), col, th);
    }
}

}  // namespace

void ChartView::drawForecast(bool under, size_t i0, size_t i1) {
    const size_t n = disp_.size();
    const forecast::Output& o = forecast_;
    if (o.phase.size() != n || n == 0) return;
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    const ImVec2 pos = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();
    const float halfSlot = std::max(1.0f, (X(tf_) - X(0)) / 2);
    if (under) {
        // The Wyckoff phase of each bar, a strip along the bottom, named where a phase of 5+ bars starts.
        const float y1 = pos.y + size.y, y0 = y1 - 6;
        for (size_t i = i0; i < i1; ++i) {
            if (o.phase[i] == forecast::NoPhase) continue;
            const float x = X(xs_[i]);
            dl->AddRectFilled(ImVec2(x - halfSlot, y0), ImVec2(x + halfSlot, y1), withAlpha(phaseColor(o.phase[i]), 150));
        }
        float lastX = -1e9f;
        for (size_t i = std::max<size_t>(i0, 1); i < i1; ++i) {
            if (o.phase[i] == o.phase[i - 1] || o.phase[i] == forecast::NoPhase) continue;
            size_t j = i;
            while (j < n && o.phase[j] == o.phase[i] && j - i < 5) ++j;
            if (j - i < 5) continue;
            const float x = X(xs_[i]);
            if (x - lastX < 90) continue;
            dl->AddText(ImVec2(x + 2, y0 - ImGui::GetTextLineHeight() - 1), withAlpha(phaseColor(o.phase[i]), 210),
                        forecast::phaseName(o.phase[i]));
            lastX = x;
        }
        return;
    }
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    std::string tip;
    // Breaks of a swing: a dashed line from the swing to the close that broke it.
    for (const auto& b : o.breaks) {
        if (b.bar < i0 || b.from >= i1 || b.bar >= n) continue;
        const ImU32 col = withAlpha(b.dir > 0 ? theme::kUp : theme::kDown, b.choch ? 230 : 150);
        const float x0 = X(xs_[b.from]), x1 = X(xs_[b.bar]), y = Y(b.level);
        dashedH(dl, x0, x1, y, col, b.choch ? 6 : 3, 3, b.choch ? 1.6f : 1.0f);
        const char* word = b.choch ? "CHoCH" : "BOS";
        const ImVec2 ts = ImGui::CalcTextSize(word);
        if (x1 - x0 > ts.x + 6) dl->AddText(ImVec2((x0 + x1 - ts.x) / 2, b.dir > 0 ? y - ts.y - 1 : y + 1), col, word);
    }
    // Swing highs and lows: higher or lower than the one before.
    for (const auto& w : o.swings) {
        if (w.bar < i0 || w.bar >= i1 || w.label == 0) continue;
        const char* word = swingWord(w.label);
        const ImVec2 ts = ImGui::CalcTextSize(word);
        const float x = X(xs_[w.bar]), y = Y(w.price);
        const ImU32 col = withAlpha(w.label == 1 || w.label == 3 ? theme::kUp : theme::kDown, 200);
        dl->AddText(ImVec2(x - ts.x / 2, w.high ? y - ts.y - 3 : y + 3), col, word);
    }
    // Wyckoff events, under the bar (spring, weakness, selling climax) or over it.
    for (const auto& e : o.events) {
        if (e.bar < i0 || e.bar >= i1) continue;
        const bool low = e.kind == forecast::Spring || e.kind == forecast::SignOfWeakness || e.kind == forecast::SellingClimax;
        const bool bull = e.kind == forecast::Spring || e.kind == forecast::SignOfStrength || e.kind == forecast::SellingClimax;
        const char* word = forecast::eventName(e.kind);
        const ImVec2 ts = ImGui::CalcTextSize(word);
        const float x = X(xs_[e.bar]), y = Y(e.price), lh = ts.y + 4;
        const ImVec2 a(x - ts.x / 2 - 3, low ? y + lh + 2 : y - 2 * lh - 2);
        dl->AddRectFilled(a, ImVec2(a.x + ts.x + 6, a.y + ts.y + 2),
                          withAlpha(bull ? IM_COL32(80, 160, 255, 255) : IM_COL32(245, 170, 60, 255), 225), 3);
        dl->AddText(ImVec2(a.x + 3, a.y + 1), IM_COL32(12, 14, 18, 255), word);
        if (mouse.x >= a.x && mouse.x <= a.x + ts.x + 6 && mouse.y >= a.y && mouse.y <= a.y + ts.y + 2)
            tip = std::string(forecast::eventWords(e.kind)) + "\n" + fmtTime(times_[e.bar], ImPlot::GetStyle().UseLocalTime);
    }
    // What each forecast expected 4 bars later: a faint dotted line to hold against the candles.
    {
        const ImU32 col = IM_COL32(200, 205, 215, 110);
        bool have = false;
        ImVec2 prev;
        for (size_t i = i0; i < i1 && i < o.expect4.size(); ++i) {
            if (!std::isfinite(o.expect4[i])) {
                have = false;
                continue;
            }
            const ImVec2 p(X(xs_[i]), Y(o.expect4[i]));
            if (have) dashedSeg(dl, prev, p, col, 2, 3, 1.0f);
            prev = p;
            have = true;
        }
    }
    // The forecast: from the last closed bar, 1 to 8 bars ahead, inside the band.
    if (o.ok && o.from < n) {
        const double x0 = xs_[o.from];
        const ImU32 col = o.strength == 0 ? IM_COL32(190, 196, 206, 255) : (o.dir > 0 ? theme::kUp : theme::kDown);
        std::vector<ImVec2> top, bot, line;
        top.push_back(ImVec2(X(x0), Y(o.base)));
        bot.push_back(top.back());
        line.push_back(top.back());
        for (int k = 0; k < forecast::kAhead; ++k) {
            const float x = X(x0 + tf_ * (k + 1));
            top.push_back(ImVec2(x, Y(o.hi[k])));
            bot.push_back(ImVec2(x, Y(o.lo[k])));
            line.push_back(ImVec2(x, Y(o.path[k])));
        }
        for (size_t k = 0; k + 1 < top.size(); ++k) dl->AddQuadFilled(top[k], top[k + 1], bot[k + 1], bot[k], withAlpha(col, 34));
        dl->AddPolyline(top.data(), static_cast<int>(top.size()), withAlpha(col, 120), 0, 1.0f);
        dl->AddPolyline(bot.data(), static_cast<int>(bot.size()), withAlpha(col, 120), 0, 1.0f);
        dl->AddPolyline(line.data(), static_cast<int>(line.size()), col, 0, 2.6f);
        for (size_t k = 1; k < line.size(); ++k) dl->AddCircleFilled(line[k], k == forecast::kJudge ? 4.0f : 2.5f, col);
        const std::string t = pctText(o.movePct, 2) + " in 4 bars";
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        const ImVec2 p = line[forecast::kJudge];
        const ImVec2 a(p.x + 6, p.y - ts.y - 6);
        dl->AddRectFilled(a, ImVec2(a.x + ts.x + 8, a.y + ts.y + 2), withAlpha(col, 230), 3);
        dl->AddText(ImVec2(a.x + 4, a.y + 1), IM_COL32(12, 14, 18, 255), t.c_str());
        if (tip.empty() && mouse.x > X(x0) && mouse.x <= line.back().x + 4 && mouse.y >= pos.y && mouse.y <= pos.y + size.y) {
            const int k = std::clamp(static_cast<int>(std::lround((ImPlot::GetPlotMousePos().x - x0) / tf_)), 1, forecast::kAhead);
            tip = std::to_string(k) + (k == 1 ? " bar" : " bars") + " ahead: " + fmt(o.path[k - 1], priceDecimals_) + " (" +
                  pctText((o.path[k - 1] / o.base - 1) * 100, 2) + ")\n8 in 10 closes landed between " + fmt(o.lo[k - 1], priceDecimals_) +
                  " and " + fmt(o.hi[k - 1], priceDecimals_) + "\nChance it ends higher: " + fmt(o.chance[k - 1] * 100, 0) + "%";
        }
    }
    if (!tip.empty() && ImPlot::IsPlotHovered()) ImGui::SetTooltip("%s", tip.c_str());

    // The forecast in a word, what weighs and its record, bottom left (the Show menu can hide it).
    if (!showSummary_) return;
    const std::string word = !o.ok ? "WARMING UP" : o.strength == 0 ? "NO CLEAR LEAN" : o.dir > 0 ? "UP" : "DOWN";
    const ImU32 wordCol = !o.ok || o.strength == 0 ? theme::kText : o.dir > 0 ? theme::kUp : theme::kDown;
    std::vector<std::pair<std::string, ImU32>> rows;
    rows.push_back({o.verdict, theme::kTextDim});
    if (o.ok) {
        const char* trend = o.trendNow > 0 ? "higher highs and lows" : o.trendNow < 0 ? "lower highs and lows" : "mixed swings";
        std::string st = std::string("Wyckoff: ") + (o.phaseNow ? forecast::phaseName(o.phaseNow) : "none yet") + ".  Structure: " + trend;
        if (o.lastBreak != 0) st += std::string(", last break ") + (o.lastBreak > 0 ? "up" : "down") + (o.lastChoch ? " (CHoCH)" : " (BOS)");
        rows.push_back({st, theme::kText});
        std::string g = "Weights now:";
        for (const auto& p : o.groups) g += " " + p.name + " " + (p.value >= 0 ? "+" : "-") + fmt(std::fabs(p.value), 2);
        rows.push_back({g, theme::kTextDim});
        std::string t = "Most weight:";
        for (size_t k = 0; k < o.top.size() && k < 3; ++k) t += std::string(k ? ", " : " ") + o.top[k].name;
        rows.push_back({t, theme::kTextDim});
    }
    const forecast::Record& rc = o.record;
    if (rc.n > 0) {
        std::string r = "Its record here: right " + fmt(100.0 * rc.hits / rc.n, 1) + "% of " + std::to_string(rc.n) +
                        " forecasts 4 bars ahead";
        if (rc.strongN > 0) r += " (strong ones " + fmt(100.0 * rc.strongHits / rc.strongN, 0) + "% of " + std::to_string(rc.strongN) + ")";
        r += "; " + fmt(100.0 * rc.inBand / rc.n, 0) + "% of closes inside its band";
        rows.push_back({r, theme::kText});
    }
    rows.push_back({"Measured on 2024-2026 (678 coins): right 50.5-52% of the time, about a coin toss; the band held 8 in 10.",
                    theme::kTextDim});
    ImFont* font = ImGui::GetFont();
    const float big = ImGui::GetFontSize() * 1.9f;
    const float lh = ImGui::GetTextLineHeightWithSpacing();
    const ImVec2 bigSize = font->CalcTextSizeA(big, FLT_MAX, 0, word.c_str());
    float w = bigSize.x;
    for (const auto& row : rows) w = std::max(w, ImGui::CalcTextSize(row.first.c_str()).x);
    const float hgt = bigSize.y + 4 + lh * static_cast<float>(rows.size());
    float y = pos.y + size.y - 18 - hgt;
    const ImVec2 b0(pos.x + 6, y - 6), b1(pos.x + 20 + w, y + hgt + 2);
    const bool faded = mouse.x >= b0.x && mouse.x <= b1.x && mouse.y >= b0.y && mouse.y <= b1.y;
    auto fade = [&](ImU32 c) { return faded ? withAlpha(c, 70) : c; };
    dl->AddRectFilled(b0, b1, IM_COL32(16, 19, 26, faded ? 40 : 215), 5);
    dl->AddText(font, big, ImVec2(pos.x + 12, y), fade(wordCol), word.c_str());
    y += bigSize.y + 4;
    for (const auto& row : rows) {
        dl->AddText(ImVec2(pos.x + 12, y), fade(row.second), row.first.c_str());
        y += lh;
    }
}

void ChartView::drawTideTurns(size_t i0, size_t i1) {
    if (tide_.strength.size() != disp_.size()) return;
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    const ImVec2 pos = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const tide::Signal* hot = nullptr;
    // Turns: a ring on the line (solid when strong) and a chevron pointing the new way.
    for (const tide::Signal& g : tide_.signals) {
        if (g.bar < i0 || g.bar >= i1 || g.bar >= disp_.size()) continue;
        const bool up = g.dir > 0;
        ImU32 col = up ? theme::kUp : theme::kDown;
        ImVec2 c(X(xs_[g.bar]), Y(disp_[g.bar].c));
        float r = g.strong ? 6.0f : 5.0f;
        dl->AddCircleFilled(c, r, theme::kChartBg);
        if (g.strong) dl->AddCircleFilled(c, r, col);
        else dl->AddCircle(c, r - 1, col, 0, 2.0f);
        float d = up ? -1.0f : 1.0f, w = 4.5f, cy = c.y + d * (r + 7);
        ImVec2 chev[3] = {ImVec2(c.x - w, cy - d * w * 0.5f), ImVec2(c.x, cy + d * w * 0.5f), ImVec2(c.x + w, cy - d * w * 0.5f)};
        dl->AddPolyline(chev, 3, col, 0, 2.0f);
        if (g.strong && g.samples > 0) {
            std::string t = fmt(100.0 * g.wins / g.samples, 0) + "%";
            ImVec2 ts = ImGui::CalcTextSize(t.c_str());
            dl->AddText(ImVec2(c.x - ts.x / 2, up ? cy - w - ts.y - 1 : cy + w + 1), col, t.c_str());
        }
        float dx = mouse.x - c.x, dy = mouse.y - c.y;
        if (dx * dx + dy * dy < 12 * 12) hot = &g;
    }
    // A turn under the mouse: the bars its paper trade covers, and its record in a tooltip.
    if (hot && ImPlot::IsPlotHovered()) {
        const tide::Signal& g = *hot;
        const tide::Settings ts;
        size_t end = g.done ? std::min(g.exitBar, disp_.size() - 1) : std::min(disp_.size() - 1, g.bar + static_cast<size_t>(ts.hold));
        ImU32 oc = !g.done ? theme::kAccent : g.outcomePct > 0 ? theme::kUp : theme::kDown;
        if (end > g.bar) {
            float x0 = X(xs_[g.bar] + tf_ / 2), x1 = X(xs_[end] + tf_ / 2);
            dl->AddRectFilled(ImVec2(x0, pos.y), ImVec2(x1, pos.y + size.y), withAlpha(oc, 22));
        }
        std::string way = g.dir > 0 ? "up" : "down";
        std::string tip = "The tide turned " + way + (g.strong ? " (strong)" : "") + "\n" + "Strength " +
                          (g.strength >= 0 ? "+" : "-") + fmt(std::fabs(g.strength), 2) +
                          ": nearly every time scale from " + tide::scaleText(tide::kScaleBars[tide::kStrengthFirst], tf_) +
                          " to " + tide::scaleText(tide::kScaleBars[tide::kStrengthLast], tf_) + " agreed the trend was " + way + ".\n";
        if (g.samples == 0) tip += "No earlier turn " + way + " had finished on this chart yet.\n";
        else
            tip += "Before it, " + std::to_string(g.wins) + " of " + std::to_string(g.samples) + " earlier turns " + way +
                   " went the right way over the next " + std::to_string(ts.hold) + " bars, " + signedPct(g.avgPct) +
                   " on average after costs (evidence " + fmt(g.t, 1) + "; strong needs " + fmt(ts.strongT, 1) + ").\n";
        tip += g.done ? "What it did: " + signedPct(g.outcomePct) + " after costs over the next " + std::to_string(ts.hold) + " bars."
                      : "Its " + std::to_string(ts.hold) + " bars are still running.";
        ImGui::SetTooltip("%s", tip.c_str());
    }

    // The verdict and the chart's own record, bottom left (the Show menu can hide it).
    if (!showSummary_) return;
    std::vector<std::pair<std::string, ImU32>> rows;
    for (const std::string& line : sentences(tide_.verdict)) rows.push_back({line, theme::kText});
    const tide::Record& a = tide_.all;
    if (a.finished > 0)
        rows.push_back({"Turns here: " + std::to_string(a.finished) + " finished, " + std::to_string(a.wins) +
                            " went the right way over the next 10 bars (" + fmt(100.0 * a.wins / a.finished, 0) + "%), " +
                            signedPct(a.avgPct) + " on average after costs.",
                        tide_.tendency ? theme::kAccent : theme::kTextDim});
    if (tideLuck_.runs > 0) {
        std::string luck = "On shuffled prices (where no trend is real): " + fmt(tideLuck_.turnsPer1000, 1) + " turns per 1000 bars";
        if (tideLuck_.finished > 0)
            luck += ", " + std::to_string(tideLuck_.wins) + " of " + std::to_string(tideLuck_.finished) + " the right way";
        luck += "; here " + fmt(1000.0 * a.signals / static_cast<double>(disp_.size()), 1) + ".";
        rows.push_back({luck, theme::kTextDim});
    }
    float lh = ImGui::GetTextLineHeightWithSpacing();
    float y = pos.y + size.y - 10 - lh * static_cast<float>(rows.size());
    float w = 0;
    for (const auto& r : rows) w = std::max(w, ImGui::CalcTextSize(r.first.c_str()).x);
    ImVec2 b0(pos.x + 6, y - 4), b1(pos.x + 18 + w, y + lh * static_cast<float>(rows.size()) + 2);
    // Under the mouse it fades, so the line behind it shows.
    const bool faded = mouse.x >= b0.x && mouse.x <= b1.x && mouse.y >= b0.y && mouse.y <= b1.y;
    dl->AddRectFilled(b0, b1, IM_COL32(16, 19, 26, faded ? 40 : 205), 4);
    for (const auto& r : rows) {
        dl->AddText(ImVec2(pos.x + 12, y), faded ? withAlpha(r.second, 70) : r.second, r.first.c_str());
        y += lh;
    }
}

void ChartView::drawTideSpectrum(bool bottom) {
    if (!ImPlot::BeginPlot("##tide", ImVec2(-1, 0), kPlotFlags)) return;
    auto [i0, i1] = visibleRange();
    // Rows in plot units: the strength on top, then each time scale, shortest first.
    constexpr double kRows = tide::kScales;
    constexpr double kStrLo = kRows + 0.45, kStrHi = kRows + 2.05, kTop = kRows + 2.15;
    std::vector<double> ticks;
    std::vector<std::string> names;
    ticks.push_back((kStrLo + kStrHi) / 2);
    names.push_back("Tide");
    for (int k = 0; k < tide::kScales; k += 2) {
        ticks.push_back(kRows - k - 0.5);
        names.push_back(tide::scaleText(tide::kScaleBars[static_cast<size_t>(k)], tf_));
    }
    std::vector<const char*> labels;
    for (const auto& n : names) labels.push_back(n.c_str());

    setupX(bottom);
    ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_Opposite | ImPlotAxisFlags_NoMenus | ImPlotAxisFlags_NoSideSwitch |
                                              ImPlotAxisFlags_NoGridLines);
    ImPlot::SetupAxisLimits(ImAxis_Y1, 0, kTop, ImPlotCond_Always);
    ImPlot::SetupAxisTicks(ImAxis_Y1, ticks.data(), static_cast<int>(ticks.size()), labels.data());
    ImPlot::SetupFinish();

    bool hovered = ImPlot::IsPlotHovered();
    if (hovered || (bottom && ImPlot::IsAxisHovered(ImAxis_X1))) anyHovered_ = true;
    const ImVec2 pos = ImPlot::GetPlotPos();
    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double v) { return ImPlot::PlotToPixels(0, v, ImAxis_X1, ImAxis_Y1).y; };
    // Bar edges on whole pixels, so neighbouring cells meet without seams.
    auto left = [&](size_t i) { return std::round(X(xs_[i] - tf_ / 2)); };
    auto right = [&](size_t i) { return std::round(X(xs_[i] + tf_ / 2)); };

    ImPlot::PushPlotClipRect();
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    auto runs = [&](double y0, double y1, auto level, auto color) {
        float ya = std::round(Y(y1)), yb = std::round(Y(y0));
        size_t i = i0;
        while (i < i1) {
            int lv = level(i);
            size_t j = i;
            while (j + 1 < i1 && level(j + 1) == lv) ++j;
            if (lv != 9) dl->AddRectFilled(ImVec2(left(i), ya), ImVec2(right(j), yb), color(lv));
            i = j + 1;
        }
    };
    if (tide_.strength.size() == disp_.size()) {
        runs(kStrLo, kStrHi, [&](size_t i) { return tideLevel(tide_.strength[i]); },
             [](int lv) { return cellColor(lv == 2 ? 3 : lv == -2 ? -3 : lv); });
        for (int k = 0; k < tide::kScales; ++k) {
            const auto& z = tide_.z[static_cast<size_t>(k)];
            runs(kRows - k - 1, kRows - k, [&](size_t i) { return zLevel(z[i]); }, cellColor);
        }
    }

    // Reading a cell: the move over that span in noise units, and how often noise alone does that.
    std::string reading = "Tide: one row per time span, shortest at the top. Gray: no bigger than noise.";
    ImU32 readingCol = theme::kTextDim;
    if (hovered && tide_.strength.size() == disp_.size()) {
        ImPlotPoint mp = ImPlot::GetPlotMousePos();
        size_t i = indexAt(mp.x);
        nextHoverX_ = xs_[i];
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) needsInitialView_ = true;
        int row = mp.y >= kStrLo - 0.2 && mp.y <= kStrHi + 0.1 ? -1 : mp.y >= 0 && mp.y < kRows ? tide::kScales - 1 - static_cast<int>(mp.y) : -2;
        if (row >= -1) {
            double y0 = row < 0 ? kStrLo : kRows - row - 1, y1 = row < 0 ? kStrHi : kRows - row;
            dl->AddRect(ImVec2(left(i), std::round(Y(y1))), ImVec2(std::max(left(i) + 2, right(i)), std::round(Y(y0))),
                        IM_COL32(255, 255, 255, 230), 0, 0, 1.5f);
            readingCol = theme::kText;
            if (row < 0) {
                double st = tide_.strength[i];
                reading = !isNum(st) ? "Strength: warming up"
                                     : "Strength " + std::string(st >= 0 ? "+" : "-") + fmt(std::fabs(st), 2) +
                                           ": how much the time scales from " +
                                           tide::scaleText(tide::kScaleBars[tide::kStrengthFirst], tf_) + " to " +
                                           tide::scaleText(tide::kScaleBars[tide::kStrengthLast], tf_) + " agree";
            } else {
                double z = tide_.z[static_cast<size_t>(row)][i];
                std::string span = tide::scaleText(tide::kScaleBars[static_cast<size_t>(row)], tf_);
                reading = !isNum(z) ? "Over " + span + ": warming up"
                                    : "Over " + span + ": " + (z >= 0 ? "up " : "down ") + fmt(std::fabs(z), 1) +
                                          " noise units, " + tide::zWord(z) + ". Noise alone does this " + chanceText(z) + ".";
            }
        }
    }
    if (showLegend_ || readingCol == theme::kText) {  // the idle hint goes with the legend; a reading always shows
        ImVec2 ts = ImGui::CalcTextSize(reading.c_str());
        dl->AddRectFilled(ImVec2(pos.x + 4, pos.y + 2), ImVec2(pos.x + 14 + ts.x, pos.y + 6 + ts.y), IM_COL32(13, 16, 21, 215), 3);
        dl->AddText(ImVec2(pos.x + 9, pos.y + 4), readingCol, reading.c_str());
    }
    ImPlot::PopPlotClipRect();
    drawCrosshair(false, bottom, false);
    ImPlot::EndPlot();
}

void ChartView::drawMain(MarketData& md, ChartSettings& s, const std::vector<PriceLine>& lines,
                         const std::vector<ChartMarker>& markers, const StrategyOverlay* overlay, bool bottom) {
    if (!ImPlot::BeginPlot("##main", ImVec2(-1, 0), kPlotFlags)) return;
    auto [i0, i1] = visibleRange();
    dateOnlyLabels_ = i1 > i0 && times_[i1 - 1] - times_[i0] > 3 * 86400.0;
    const bool compassOn = s.type == ChartType::Compass && compass_.call.size() == disp_.size();
    const bool oddsOn = s.type == ChartType::Odds && odds_.move.size() == disp_.size();
    const bool forecastOn = s.type == ChartType::Forecast && forecast_.phase.size() == disp_.size();
    const bool lineType = s.type == ChartType::Line || s.type == ChartType::StepLine || s.type == ChartType::Area ||
                          s.type == ChartType::Baseline || s.type == ChartType::Tide || s.type == ChartType::Compass ||
                          s.type == ChartType::Odds;
    // Tide: just the bars and its spectrum. Compass: just the pearls and the calls. Odds: the reach and the calls.
    const bool showVolume = s.showVolume && s.type != ChartType::Tide && s.type != ChartType::Compass && s.type != ChartType::Odds;

    // Visible price range for auto-scaling.
    double lo = INFINITY, hi = -INFINITY, maxVol = 0;
    const bool closesOnly = lineType && s.type != ChartType::Tide;  // Tide draws each bar's high-low range
    for (size_t i = i0; i < i1; ++i) {
        const Candle& c = disp_[i];
        lo = std::min(lo, closesOnly ? c.c : c.l);
        hi = std::max(hi, closesOnly ? c.c : c.h);
        maxVol = std::max(maxVol, c.v);
    }
    // The Forecast chart: its band ahead stays in view.
    if (forecastOn && forecast_.ok && forecast_.from < xs_.size() && xMax_ > xs_[forecast_.from])
        for (int k = 0; k < forecast::kAhead; ++k) {
            lo = std::min(lo, forecast_.lo[k]);
            hi = std::max(hi, forecast_.hi[k]);
        }
    for (const auto& in : inds_) {
        if (in.pane != ind::Pane::Overlay) continue;
        for (const auto& l : in.out.lines) {
            if (l.hidden) continue;
            long j0 = std::max<long>(0, static_cast<long>(i0) - l.shift);
            long j1 = std::min<long>(static_cast<long>(l.v.size()), static_cast<long>(i1) - l.shift);
            for (long j = j0; j < j1; ++j) {
                double v = l.v[static_cast<size_t>(j)];
                if (!isNum(v)) continue;
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
        }
    }
    if (compassOn) {
        // Keep the entry of every call made on screen in view: its lane is drawn against it.
        for (const auto& k : compass_.calls) {
            if (!k.shown || k.start < i0 || k.start >= i1) continue;
            lo = std::min(lo, k.entry);
            hi = std::max(hi, k.entry);
        }
    }
    if (oddsOn) {
        // Every target on screen, and both levels of the call open now: its box is the point.
        for (const auto& k : odds_.calls) {
            const size_t end = k.open ? disp_.size() - 1 : k.end;
            if (!k.shown || end < i0 || k.start >= i1) continue;
            lo = std::min(lo, k.target);
            hi = std::max(hi, k.target);
            if (k.open || k.result < 0) {
                lo = std::min(lo, k.stop);
                hi = std::max(hi, k.stop);
            }
        }
    }
    if (s.type == ChartType::Proof && proof_.fair.size() == disp_.size()) {
        for (size_t i = i0; i < i1; ++i) {
            if (!isNum(proof_.bandHi[i])) continue;
            lo = std::min(lo, proof_.bandLo[i]);
            hi = std::max(hi, proof_.bandHi[i]);
        }
        if (!proof_.cone90Hi.empty() && xs_.back() + tf_ <= xMax_ && xs_.back() >= xMin_) {
            size_t k = std::min(proof_.cone90Hi.size(), static_cast<size_t>(std::max(0.0, (xMax_ - xs_.back()) / tf_)));
            for (size_t j = 0; j < k; ++j) {
                lo = std::min(lo, proof_.cone90Lo[j]);
                hi = std::max(hi, proof_.cone90Hi[j]);
            }
        }
    }
    if (overlay) {
        // Keep Claude's example trades fully in view.
        for (const auto& t : overlay->trades) {
            double xa = xOfTime(t.entryTime), xb = t.exitTime > 0 ? xOfTime(t.exitTime) : xs_.back();
            if (xb < xMin_ || xa > xMax_) continue;
            for (double p : {t.entryPrice, t.stopLoss, t.takeProfit}) {
                if (p <= 0) continue;
                lo = std::min(lo, p);
                hi = std::max(hi, p);
            }
        }
    }
    if (!(lo < hi)) {
        double c = disp_.back().c;
        lo = c * 0.99;
        hi = c * 1.01;
    }
    if (s.autoScale || !(yMax_ > yMin_)) {
        double pad = (hi - lo) * 0.08;
        double volRoom = showVolume ? (hi - lo) * 0.12 : 0;  // room for the volume histogram
        yMin_ = lo - pad - volRoom;
        yMax_ = hi + pad;
    }

    setupX(bottom);
    ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_Opposite | ImPlotAxisFlags_NoMenus | ImPlotAxisFlags_NoSideSwitch |
                                              (showGrid_ ? 0 : ImPlotAxisFlags_NoGridLines));
    ImPlot::SetupAxisFormat(ImAxis_Y1, yFmt_);
    ImPlot::SetupAxisLimits(ImAxis_Y1, yMin_, yMax_, ImPlotCond_Always);  // price range is managed here
    if (showVolume) {
        ImPlot::SetupAxis(ImAxis_Y2, nullptr, ImPlotAxisFlags_NoDecorations | ImPlotAxisFlags_NoHighlight | ImPlotAxisFlags_NoMenus);
        ImPlot::SetupAxisLimits(ImAxis_Y2, 0, std::max(1e-9, maxVol) * 5.5, ImPlotCond_Always);
    }
    ImPlot::SetupFinish();

    const auto X = [](double x) { return ImPlot::PlotToPixels(x, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double p) { return ImPlot::PlotToPixels(0, p, ImAxis_X1, ImAxis_Y1).y; };
    double pps = (X(xMax_) - X(xMin_)) / std::max(1e-9, xMax_ - xMin_);
    float halfW = static_cast<float>(std::max(0.5, tf_ * pps * (indexMode_ ? 0.46 : 0.36)));
    const float fullHalfW = static_cast<float>(std::max(0.5, tf_ * pps * 0.48));
    ImVec2 plotPos = ImPlot::GetPlotPos(), plotSize = ImPlot::GetPlotSize();
    plotLeft_ = plotPos.x;
    plotTop_ = plotPos.y;
    plotW_ = plotSize.x;
    plotH_ = plotSize.y;
    bool hovered = ImPlot::IsPlotHovered();
    mainHovered_ = hovered;
    priceAxisHovered_ = ImPlot::IsAxisHovered(ImAxis_Y1);
    if (hovered || priceAxisHovered_ || (bottom && ImPlot::IsAxisHovered(ImAxis_X1))) anyHovered_ = true;
    if (priceAxisHovered_) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

    ImPlot::PushPlotClipRect();
    ImDrawList* dl = ImPlot::GetPlotDrawList();

    // Volume histogram on the hidden second axis.
    if (showVolume) {
        float base = ImPlot::PlotToPixels(0, 0, ImAxis_X1, ImAxis_Y2).y;
        for (size_t i = i0; i < i1; ++i) {
            const Candle& c = indexMode_ ? disp_[i] : md.candles()[i];  // real candle colors unless Renko / volume
            float x = X(xs_[i]);
            float y = ImPlot::PlotToPixels(0, c.v, ImAxis_X1, ImAxis_Y2).y;
            dl->AddRectFilled(ImVec2(x - halfW, y), ImVec2(x + halfW, base),
                              c.c >= c.o ? IM_COL32(38, 194, 129, 55) : IM_COL32(240, 82, 82, 55));
        }
    }
    ImPlot::PopPlotClipRect();

    if (s.type == ChartType::Proof) {
        ImPlot::PushPlotClipRect();
        drawProof(true, i0, i1);
        ImPlot::PopPlotClipRect();
    }
    if (forecastOn) {
        ImPlot::PushPlotClipRect();
        drawForecast(true, i0, i1);
        ImPlot::PopPlotClipRect();
    }

    // Overlay indicator bands and lines underneath the candles.
    for (const auto& in : inds_)
        if (in.pane == ind::Pane::Overlay) drawLines(in.out, i0, i1, in.inst.uid);

    ImPlot::PushPlotClipRect();
    dl = ImPlot::GetPlotDrawList();
    switch (s.type) {
        case ChartType::Candles:
        case ChartType::HeikinAshi:
        case ChartType::HollowCandles:
        case ChartType::VolumeCandles:
        case ChartType::Renko:
        case ChartType::Proof:
        case ChartType::Pulse:
        case ChartType::Forecast:
        case ChartType::Bars: {
            const bool proofAlpha = s.type == ChartType::Proof && proof_.salience.size() == disp_.size();
            const bool pulseLook = s.type == ChartType::Pulse && pulseInfo_.size() == disp_.size();
            for (size_t i = i0; i < i1; ++i) {
                const Candle& c = disp_[i];
                bool up = c.c >= c.o;
                ImU32 col = up ? theme::kUp : theme::kDown;
                if (s.type == ChartType::HollowCandles && i > 0) col = c.c >= disp_[i - 1].c ? theme::kUp : theme::kDown;
                // Proof chart: candles that say little fade, the ones that matter stand out.
                if (proofAlpha) col = withAlpha(col, 55 + static_cast<int>(200 * proof_.salience[i]));
                float x = X(xs_[i]);
                float yh = Y(c.h), yl = Y(c.l), yo = Y(c.o), yc = Y(c.c);
                float hw = halfW;
                if (s.type == ChartType::VolumeCandles) {
                    // Body width follows volume: the heaviest visible bar gets a full slot.
                    double share = maxVol > 0 ? c.v / maxVol : 1.0;
                    hw = std::max(0.75f, fullHalfW * static_cast<float>(std::clamp(share, 0.1, 1.0)));
                }
                if (pulseLook) {
                    // Every pulse candle holds the same movement. Solid when that movement went
                    // one way, faint when it went back and forth; wider when it took more
                    // volume than usual to move the price.
                    const pulse::Info& in = pulseInfo_[i];
                    double oneWay = std::clamp((std::fabs(in.z) - 0.4) / 1.6, 0.0, 1.0);
                    col = withAlpha(col, 60 + static_cast<int>(195 * oneWay));
                    hw = std::max(0.75f, fullHalfW * static_cast<float>(std::clamp(0.62 * std::sqrt(std::max(0.0, in.effort)), 0.3, 1.0)));
                }
                if (s.type == ChartType::Bars) {
                    dl->AddLine(ImVec2(x, yh), ImVec2(x, yl), col, 1.5f);
                    dl->AddLine(ImVec2(x - hw, yo), ImVec2(x, yo), col, 1.5f);
                    dl->AddLine(ImVec2(x, yc), ImVec2(x + hw, yc), col, 1.5f);
                    continue;
                }
                float top = std::min(yo, yc), bot = std::max(yo, yc);
                if (bot - top < 1) bot = top + 1;
                if (hw < 1.2f) {
                    dl->AddLine(ImVec2(x, yh), ImVec2(x, yl), col);
                    continue;
                }
                if (s.type == ChartType::HollowCandles && up) {
                    dl->AddLine(ImVec2(x, yh), ImVec2(x, top), col);
                    dl->AddLine(ImVec2(x, bot), ImVec2(x, yl), col);
                    dl->AddRect(ImVec2(x - hw, top), ImVec2(x + hw, bot), col);
                } else if (s.type == ChartType::Renko) {
                    dl->AddRectFilled(ImVec2(x - hw, top), ImVec2(x + hw, bot), col);
                    dl->AddRect(ImVec2(x - hw, top), ImVec2(x + hw, bot), IM_COL32(0, 0, 0, 90));
                } else {
                    dl->AddLine(ImVec2(x, yh), ImVec2(x, yl), col);
                    dl->AddRectFilled(ImVec2(x - hw, top), ImVec2(x + hw, bot), col);
                }
            }
            break;
        }
        case ChartType::Baseline: {
            double base = (lo + hi) / 2;
            float yb = Y(base);
            dashedH(dl, plotPos.x, plotPos.x + plotSize.x, yb, theme::kLevel);
            for (size_t i = i0; i + 1 < i1; ++i) {
                ImVec2 a(X(xs_[i]), Y(closes_[i])), b(X(xs_[i + 1]), Y(closes_[i + 1]));
                bool above = (closes_[i] + closes_[i + 1]) / 2 >= base;
                ImU32 col = above ? theme::kUp : theme::kDown;
                dl->AddQuadFilled(a, b, ImVec2(b.x, yb), ImVec2(a.x, yb), withAlpha(col, 40));
                dl->AddLine(a, b, col, 2.0f);
            }
            break;
        }
        case ChartType::Tide: drawTideLine(i0, i1, halfW); break;
        case ChartType::Compass: drawCompass(i0, i1, halfW); break;
        case ChartType::Odds: drawOdds(i0, i1, halfW); break;
        default: break;
    }
    ImPlot::PopPlotClipRect();

    if (s.type == ChartType::Line || s.type == ChartType::StepLine || s.type == ChartType::Area) {
        size_t j0 = i0 > 0 ? i0 - 1 : 0;
        size_t j1 = std::min(xs_.size(), i1 + 1);
        int count = static_cast<int>(j1 - j0);
        ImPlotSpec spec;
        spec.LineColor = theme::v4(theme::kAccent);
        spec.LineWeight = 2.0f;
        spec.Flags = ImPlotItemFlags_NoLegend | ImPlotItemFlags_NoFit;
        if (s.type == ChartType::Area) {
            ImPlotSpec fill;
            fill.FillColor = theme::v4(theme::kAccent);
            fill.FillAlpha = 0.18f;
            fill.Flags = ImPlotItemFlags_NoLegend | ImPlotItemFlags_NoFit;
            ImPlot::PlotShaded("##area", xs_.data() + j0, closes_.data() + j0, count, -INFINITY, fill);
        }
        if (s.type == ChartType::StepLine) ImPlot::PlotStairs("##price", xs_.data() + j0, closes_.data() + j0, count, spec);
        else ImPlot::PlotLine("##price", xs_.data() + j0, closes_.data() + j0, count, spec);
    }

    ImPlot::PushPlotClipRect();
    dl = ImPlot::GetPlotDrawList();
    if (s.type == ChartType::Proof) drawProof(false, i0, i1);
    if (pulseMode_) drawPulse(md, i0, i1);
    if (s.type == ChartType::Tide) drawTideTurns(i0, i1);
    if (compassOn) drawCompassMarks(i0, i1);
    if (oddsOn) drawOddsMarks(i0, i1);
    if (forecastOn) drawForecast(false, i0, i1);
    if (overlay) drawOverlay(*overlay);

    // Position / order / stop lines.
    for (const auto& pl : lines) {
        float y = Y(pl.price);
        if (y < plotPos.y || y > plotPos.y + plotSize.y) continue;
        dashedH(dl, plotPos.x, plotPos.x + plotSize.x, y, pl.color, 6, 4);
        ImVec2 ts = ImGui::CalcTextSize(pl.label.c_str());
        ImVec2 a(plotPos.x + 8, y - ts.y / 2 - 2), b(a.x + ts.x + 10, y + ts.y / 2 + 2);
        dl->AddRectFilled(a, b, withAlpha(pl.color, 235), 3);
        dl->AddText(ImVec2(a.x + 5, a.y + 2), IM_COL32(12, 14, 18, 255), pl.label.c_str());
    }

    // Fill markers.
    for (const auto& m : markers) {
        auto it = std::upper_bound(times_.begin(), times_.end(), m.time);
        if (it == times_.begin()) continue;
        size_t i = static_cast<size_t>(it - times_.begin()) - 1;
        if (xs_[i] < xMin_ - tf_ || xs_[i] > xMax_ + tf_) continue;
        float x = X(xs_[i]);
        float y = Y(m.price);
        float sz = 6;
        if (m.buy) {
            dl->AddTriangleFilled(ImVec2(x, y + 3), ImVec2(x - sz, y + 3 + sz * 1.5f), ImVec2(x + sz, y + 3 + sz * 1.5f),
                                  theme::kUp);
        } else {
            dl->AddTriangleFilled(ImVec2(x, y - 3), ImVec2(x - sz, y - 3 - sz * 1.5f), ImVec2(x + sz, y - 3 - sz * 1.5f),
                                  theme::kDown);
        }
    }

    // Last price line.
    const Candle& lastRaw = md.candles().back();
    double lastPx = md.ticker().last > 0 && md.ticker().symbol == md.symbol() ? md.ticker().last : lastRaw.c;
    ImU32 lastCol = lastPx >= lastRaw.o ? theme::kUp : theme::kDown;
    if (s.showLastPrice) dashedH(dl, plotPos.x, plotPos.x + plotSize.x, Y(lastPx), withAlpha(lastCol, 170), 2, 3);
    ImPlot::PopPlotClipRect();
    for (const auto& pl : lines) ImPlot::TagY(pl.price, theme::v4(pl.color), yFmt_, pl.price);
    if (s.showLastPrice) ImPlot::TagY(lastPx, theme::v4(lastCol), yFmt_, lastPx);

    if (hovered) {
        nextHoverX_ = xs_[indexAt(ImPlot::GetPlotMousePos().x)];
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) needsInitialView_ = true;
    }
    drawCrosshair(hovered, bottom, true);

    // Legend: symbol, OHLC of the hovered (or last) bar, overlay values.
    ImPlot::PushPlotClipRect();
    dl = ImPlot::GetPlotDrawList();
    if (s.showLegend) {
    size_t idx = hoverIdx_ >= 0 && static_cast<size_t>(hoverIdx_) < disp_.size() ? static_cast<size_t>(hoverIdx_)
                                                                                   : disp_.size() - 1;
    const Candle& c = disp_[idx];
    double prev = idx > 0 ? disp_[idx - 1].c : c.o;
    double chg = prev != 0 ? (c.c - prev) / prev * 100 : 0;
    ImU32 cc = c.c >= c.o ? theme::kUp : theme::kDown;
    // A Tide bar is colored by its own move against noise, not by its open.
    const double barZ = s.type == ChartType::Tide && idx < tide_.bar.size() ? static_cast<double>(tide_.bar[idx]) : kNaN;
    if (s.type == ChartType::Tide) {
        int lv = zLevel(barZ);
        cc = lv == 0 || lv == 9 ? theme::kText : closeColor(lv);
    }
    float lh = ImGui::GetTextLineHeightWithSpacing();
    TextRun r{dl, ImVec2(plotPos.x + 8, plotPos.y + 6)};
    r.put(md.symbol(), theme::kText);
    r.put("  " + std::string(md.timeframe().label) + "  " + categoryLabel(md.category()), theme::kTextDim);
    if (pulseMode_) r.put("  Pulse " + fmt(pulse::unitPct(pulseUnit_), 2) + "%", theme::kTextDim);
    else if (volumeMode_) r.put("  Volume candles of " + fmtCompact(barVolume_), theme::kTextDim);
    else if (indexMode_) r.put("  Renko box " + fmt(renkoBox_, priceDecimals_), theme::kTextDim);
    r.gap(14);
    const int pd = priceDecimals_;
    r.put("O ", theme::kTextDim);
    r.put(fmt(c.o, pd), cc);
    r.put("  H ", theme::kTextDim);
    r.put(fmt(c.h, pd), cc);
    r.put("  L ", theme::kTextDim);
    r.put(fmt(c.l, pd), cc);
    r.put("  C ", theme::kTextDim);
    r.put(fmt(c.c, pd), cc);
    r.put("  " + std::string(chg >= 0 ? "+" : "") + fmt(chg, 2) + "%", cc);
    r.put("  Vol ", theme::kTextDim);
    r.put(fmtCompact(disp_[idx].v), theme::kText);
    if (indexMode_) r.put("  " + fmtTime(times_[idx], ImPlot::GetStyle().UseLocalTime), theme::kTextDim);
    if (idx + 1 == disp_.size() && !indexMode_) {
        double left = lastRaw.t + tf_ - nowSeconds();
        if (left > 0 && left < tf_ * 2) {
            int secs = static_cast<int>(left);
            char buf[32];
            if (secs >= 3600) std::snprintf(buf, sizeof(buf), "  closes in %dh %02dm", secs / 3600, (secs % 3600) / 60);
            else std::snprintf(buf, sizeof(buf), "  closes in %02d:%02d", secs / 60, secs % 60);
            r.put(buf, theme::kTextDim);
        }
    }
    float y = plotPos.y + 6 + lh;
    if (s.type == ChartType::Tide && idx < tide_.strength.size()) {
        // This bar's own move against noise, then the tide on it.
        double st = tide_.strength[idx];
        TextRun t{dl, ImVec2(plotPos.x + 8, y)};
        if (isNum(barZ)) {
            int lv = zLevel(barZ);
            t.put("Bar ", theme::kTextDim);
            t.put(std::string(barZ >= 0 ? "up " : "down ") + fmt(std::fabs(barZ), 1) + " noise units, " + tide::zWord(barZ),
                  lv == 0 ? theme::kTextDim : closeColor(lv));
        } else {
            t.put("Bar: warming up", theme::kTextDim);
        }
        t.gap(18);
        t.put("Tide ", theme::kTextDim);
        if (!isNum(st)) {
            t.put("warming up", theme::kTextDim);
        } else {
            ImU32 col = st >= 0.3 ? theme::kUp : st <= -0.3 ? theme::kDown : theme::kTextDim;
            t.put(std::string(st >= 0 ? "+" : "-") + fmt(std::fabs(st), 2), col);
            t.put(st >= 0.6 ? "  rising tide" : st >= 0.3 ? "  leaning up" : st <= -0.6 ? "  falling tide"
                  : st <= -0.3 ? "  leaning down" : "  slack: no bigger than noise", col);
        }
        y += lh;
    }
    if (s.type == ChartType::Compass && idx < compass_.call.size()) {
        // The call held after this bar's close, and the reading it came from.
        const int cl = compass_.call[idx];
        const float rd = compass_.reading[idx];
        TextRun t{dl, ImVec2(plotPos.x + 8, y)};
        t.put("Call ", theme::kTextDim);
        t.put(compass::callWord(cl), cl > 0 ? theme::kUp : cl < 0 ? theme::kDown : theme::kText);
        t.gap(18);
        t.put("Trend 4-30 days ", theme::kTextDim);
        if (std::isfinite(rd)) {
            ImU32 col = rd > 0.5f ? theme::kUp : rd < -0.5f ? theme::kDown : theme::kTextDim;
            t.put(std::string(rd >= 0 ? "+" : "-") + fmt(std::fabs(rd), 2), col);
            t.put(rd > 0.5f ? "  up" : rd < -0.5f ? "  down" : "  no clear trend", col);
        } else {
            t.put("warming up", theme::kTextDim);
        }
        y += lh;
    }
    if (s.type == ChartType::Odds && idx < odds_.move.size()) {
        // The chances a call made at this bar's close would have had, and the day move.
        const float pl = odds_.chanceLong[idx], ps = odds_.chanceShort[idx], m = odds_.move[idx];
        TextRun t{dl, ImVec2(plotPos.x + 8, y)};
        if (std::isfinite(pl) && std::isfinite(ps)) {
            // The bar still forming makes no call: its chances are what a call would get if it closed now.
            const bool forming = idx + 1 == odds_.move.size() && times_[idx] + tf_ > nowSeconds();
            t.put(forming ? "If it closed now: LONG " : "Chance LONG ", theme::kTextDim);
            t.put(fmt(std::floor(pl * 100), 0) + "%", pl >= odds_.callLong ? theme::kUp : theme::kText);
            t.gap(12);
            t.put("SHORT ", theme::kTextDim);
            t.put(fmt(std::floor(ps * 100), 0) + "%", ps >= odds_.callShort ? theme::kDown : theme::kText);
            t.gap(18);
            t.put("Typical day move " + fmt(m * 100, 1) + "%", theme::kTextDim);
        } else {
            t.put("Warming up: the chances read the last 30 days", theme::kTextDim);
        }
        y += lh;
    }
    if (s.type == ChartType::Forecast && idx < forecast_.phase.size()) {
        // The Wyckoff phase at this bar and the forecast its close made for 4 bars later.
        TextRun t{dl, ImVec2(plotPos.x + 8, y)};
        const int ph = forecast_.phase[idx];
        t.put("Wyckoff ", theme::kTextDim);
        t.put(ph ? forecast::phaseName(ph) : "-", ph ? phaseColor(ph) : theme::kTextDim);
        const float z = idx < forecast_.z4.size() ? forecast_.z4[idx] : NAN;
        if (std::isfinite(z) && forecast_.sigma > 0) {
            t.gap(14);
            t.put("Forecast 4 bars ahead ", theme::kTextDim);
            const double mv = std::expm1(z * 2.0 * forecast_.sigma) * 100;  // in today's noise: close enough to read
            t.put(pctText(mv, 2), z > 0 ? theme::kUp : z < 0 ? theme::kDown : theme::kText);
            if (idx + forecast::kJudge < disp_.size()) {
                const double real = (disp_[idx + forecast::kJudge].c / disp_[idx].c - 1) * 100;
                t.gap(10);
                t.put("came " + pctText(real, 2), theme::kTextDim);
            }
        }
        y += lh;
    }
    if (pulseMode_ && idx < pulseInfo_.size()) {
        // What this pulse candle is made of and how it moved.
        const pulse::Info& in = pulseInfo_[idx];
        const auto& real = md.candles();
        TextRun t{dl, ImVec2(plotPos.x + 8, y)};
        if (in.last < real.size()) {
            size_t n = in.last - in.first + 1;
            double took = real[in.last].t + md.timeframe().seconds - real[in.first].t;
            t.put(std::to_string(n) + " " + md.timeframe().label + (n == 1 ? " candle over " : " candles over ") +
                      pulse::durationText(took),
                  theme::kTextDim);
        }
        t.put("   " + pulse::convictionText(in.z), in.z >= 0 ? theme::kUp : theme::kDown);
        t.put(" (conviction " + std::string(in.z >= 0 ? "+" : "") + fmt(in.z, 1) + ")", theme::kTextDim);
        t.put("   " + pulse::effortText(in.effort) + " effort (" + fmt(in.effort, 1) + "x volume per move)", theme::kTextDim);
        if (idx + 1 == disp_.size()) t.put("   forming, " + fmt(std::min(in.move, 1.0) * 100, 0) + "% full", theme::kAccent);
        y += lh;
    }
    for (const auto& in : inds_) {
        if (in.pane != ind::Pane::Overlay) continue;
        TextRun t{dl, ImVec2(plotPos.x + 8, y)};
        t.put(ind::label(in.inst), in.inst.color);
        for (const auto& l : in.out.lines) {
            if (l.hidden) continue;
            long j = static_cast<long>(idx) - l.shift;
            double v = j >= 0 && static_cast<size_t>(j) < l.v.size() ? l.v[static_cast<size_t>(j)] : kNaN;
            t.put("  " + (isNum(v) ? fmt(v, pd) : std::string("-")), l.color);
        }
        y += lh;
    }
    }  // showLegend
    if (md.loading()) {
        const char* msg = "loading history...";
        ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(ImVec2(plotPos.x + plotSize.x - ts.x - 10, plotPos.y + 6), theme::kTextDim, msg);
    }

    // Chips: price auto-scale toggle and "back to the latest bar".
    float right = plotPos.x + plotSize.x - 6, bottomY = plotPos.y + plotSize.y - 6;
    if (chip("Auto", right, bottomY, s.autoScale)) s.autoScale = !s.autoScale;
    if (ImGui::IsMouseHoveringRect(ImVec2(right - 60, bottomY - 30), ImVec2(right, bottomY)))
        ImGui::SetTooltip("Auto-scale prices (or double-click the price axis).\nDrag or scroll the price axis to scale by hand.");
    if (xs_.back() > xMax_ - tf_ * 0.5 || xs_.back() < xMin_) {
        float autoW = ImGui::CalcTextSize("Auto").x + 14;
        if (chip("Latest >>", right - autoW - 6, bottomY, false)) goLatest_ = true;
    }
    ImPlot::PopPlotClipRect();
    ImPlot::EndPlot();
}

void ChartView::drawPane(const Ind& in, bool bottom) {
    char id[32];
    std::snprintf(id, sizeof(id), "##pane%d", in.inst.uid);
    if (!ImPlot::BeginPlot(id, ImVec2(-1, 0), kPlotFlags)) return;
    auto [i0, i1] = visibleRange();
    const auto& out = in.out;

    double lo = INFINITY, hi = -INFINITY;
    bool fixed = out.fixedMin != out.fixedMax;
    if (fixed) {
        lo = out.fixedMin;
        hi = out.fixedMax;
    } else {
        for (const auto& l : out.lines) {
            for (size_t j = i0; j < i1 && j < l.v.size(); ++j) {
                if (!isNum(l.v[j])) continue;
                lo = std::min(lo, l.v[j]);
                hi = std::max(hi, l.v[j]);
            }
            if (l.draw == ind::Draw::Histogram) {
                lo = std::min(lo, 0.0);
                hi = std::max(hi, 0.0);
            }
        }
        for (double lv : out.levels) {
            lo = std::min(lo, lv);
            hi = std::max(hi, lv);
        }
        if (!(lo < hi)) {
            lo = isNum(lo) && lo != INFINITY ? lo - 1 : 0;
            hi = lo + 2;
        }
    }
    double pad = (hi - lo) * (fixed ? 0.04 : 0.1);

    setupX(bottom);
    ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_Opposite | ImPlotAxisFlags_NoMenus | ImPlotAxisFlags_NoSideSwitch |
                                              (showGrid_ ? 0 : ImPlotAxisFlags_NoGridLines));
    ImPlot::SetupAxisFormat(ImAxis_Y1, compactFormatter);
    ImPlot::SetupAxisLimits(ImAxis_Y1, lo - pad, hi + pad, ImPlotCond_Always);
    ImPlot::SetupFinish();

    bool hovered = ImPlot::IsPlotHovered();
    if (hovered || (bottom && ImPlot::IsAxisHovered(ImAxis_X1))) anyHovered_ = true;

    ImVec2 plotPos = ImPlot::GetPlotPos(), plotSize = ImPlot::GetPlotSize();
    ImPlot::PushPlotClipRect();
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    for (double lv : out.levels) {
        float y = ImPlot::PlotToPixels(0, lv).y;
        dashedH(dl, plotPos.x, plotPos.x + plotSize.x, y, theme::kLevel);
    }
    ImPlot::PopPlotClipRect();

    drawLines(out, i0, i1, in.inst.uid);

    if (hovered) {
        nextHoverX_ = xs_[indexAt(ImPlot::GetPlotMousePos().x)];
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) needsInitialView_ = true;
    }
    drawCrosshair(hovered, bottom, false);

    ImPlot::PushPlotClipRect();
    dl = ImPlot::GetPlotDrawList();
    size_t idx = hoverIdx_ >= 0 && static_cast<size_t>(hoverIdx_) < xs_.size() ? static_cast<size_t>(hoverIdx_)
                                                                                 : xs_.size() - 1;
    TextRun t{dl, ImVec2(plotPos.x + 8, plotPos.y + 4)};
    t.put(ind::label(in.inst), in.inst.color);
    for (const auto& l : out.lines) {
        if (!showLegend_) break;
        double v = idx < l.v.size() ? l.v[idx] : kNaN;
        ImU32 col = l.color;
        if (l.draw == ind::Draw::Histogram)
            col = (!l.sign.empty() ? l.sign[idx] > 0 : v >= 0) ? theme::kUp : theme::kDown;
        t.put("  " + valueText(v), col);
    }
    ImPlot::PopPlotClipRect();
    ImPlot::EndPlot();
}

}  // namespace cw
