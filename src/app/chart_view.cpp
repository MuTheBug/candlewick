#include "app/chart_view.hpp"

#include <imgui.h>
#include <implot.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/theme.hpp"
#include "core/util.hpp"

namespace cw {

namespace {

constexpr ImPlotFlags kPlotFlags = ImPlotFlags_NoTitle | ImPlotFlags_NoLegend | ImPlotFlags_NoMouseText |
                                   ImPlotFlags_NoBoxSelect | ImPlotFlags_NoMenus;

ImU32 withAlpha(ImU32 c, int a) { return (c & 0x00FFFFFFu) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT); }

void dashedH(ImDrawList* dl, float x0, float x1, float y, ImU32 col, float dash = 4, float gap = 4) {
    for (float x = x0; x < x1; x += dash + gap) dl->AddLine(ImVec2(x, y), ImVec2(std::min(x + dash, x1), y), col);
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

}  // namespace

size_t ChartView::indexAt(double t) const {
    if (xs_.empty()) return 0;
    auto it = std::lower_bound(xs_.begin(), xs_.end(), t);
    if (it == xs_.end()) return xs_.size() - 1;
    size_t i = static_cast<size_t>(it - xs_.begin());
    if (i > 0 && std::fabs(xs_[i - 1] - t) < std::fabs(xs_[i] - t)) --i;
    return i;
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

void ChartView::rebuild(const MarketData& md, const ChartSettings& s) {
    std::string renkoKey = std::to_string(s.renkoUseAtr) + "/" + std::to_string(s.renkoAtrLength) + "/" +
                           std::to_string(s.renkoBox);
    std::string key = renkoKey + "|";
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
    const bool renkoChanged = renkoKey != cacheRenkoKey_;
    cacheVersion_ = md.version();
    cacheSeries_ = md.seriesId();
    cacheType_ = s.type;
    cacheKey_ = key;
    cacheRenkoKey_ = renkoKey;
    cacheFirstRawT_ = c.empty() ? 0 : c.front().t;

    indexMode_ = s.type == ChartType::Renko;
    if (indexMode_) {
        double box = !s.renkoUseAtr && s.renkoBox > 0 ? s.renkoBox : ind::renkoAtrBox(c, s.renkoAtrLength);
        if (const Instrument* ins = md.currentInstrument(); ins && ins->tickSize > 0)
            box = std::max(ins->tickSize, roundToStep(box, ins->tickSize));
        // A box far smaller than price would produce an unreadable wall of bricks.
        if (!c.empty()) box = std::max(box, c.back().c * 0.0002);
        renkoBox_ = box;
        disp_ = ind::renko(c, box);
    } else {
        disp_ = s.type == ChartType::HeikinAshi ? ind::heikinAshi(c) : c;
    }
    xs_.resize(disp_.size());
    times_.resize(disp_.size());
    closes_.resize(disp_.size());
    for (size_t i = 0; i < disp_.size(); ++i) {
        times_[i] = disp_[i].t;
        xs_[i] = indexMode_ ? static_cast<double>(i) : disp_[i].t;
        closes_[i] = disp_[i].c;
    }
    if (indexMode_ != wasIndex || (indexMode_ && renkoChanged)) {
        needsInitialView_ = true;  // the x units changed
    } else if (indexMode_ && prepended && disp_.size() > oldCount) {
        // Older history adds bricks at the front; keep the same bricks on screen.
        double d = static_cast<double>(disp_.size() - oldCount);
        xMin_ += d;
        xMax_ += d;
        lastBarT_ += d;
    }
    // Indicators follow what is drawn for Renko (bricks), and the real candles otherwise.
    const std::vector<Candle>& src = indexMode_ ? disp_ : c;
    inds_.clear();
    for (const auto& in : s.indicators) {
        if (!in.visible) continue;
        const ind::IndicatorDef* def = ind::find(in.id);
        if (!def) continue;
        inds_.push_back({in, def->compute(src, in.params, in.color), def->pane});
    }
}

void ChartView::draw(MarketData& md, ChartSettings& s, const std::vector<PriceLine>& lines,
                     const std::vector<ChartMarker>& markers) {
    if (const Instrument* ins = md.currentInstrument()) priceDecimals_ = decimalsOf(ins->tickSizeStr);
    else if (!md.candles().empty()) priceDecimals_ = md.candles().back().c < 1 ? 6 : (md.candles().back().c < 100 ? 4 : 2);
    std::snprintf(yFmt_, sizeof(yFmt_), "%%.%df", std::clamp(priceDecimals_, 0, 10));

    rebuild(md, s);
    tf_ = indexMode_ ? 1.0 : md.timeframe().seconds;  // width of one slot in x units

    ImVec2 avail = ImGui::GetContentRegionAvail();
    if (disp_.empty()) {
        std::string msg = md.error().empty() ? (md.loading() ? "Loading " + md.symbol() + " ..." : "No data yet")
                                             : md.error();
        if (indexMode_ && !md.candles().empty())
            msg = "No Renko bricks yet: price has not moved one box (" + fmt(renkoBox_, priceDecimals_) + ")";
        ImVec2 ts = ImGui::CalcTextSize(msg.c_str());
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (avail.x - ts.x) / 2,
                                   ImGui::GetCursorPosY() + avail.y / 2 - ts.y));
        ImGui::TextDisabled("%s", msg.c_str());
        return;
    }

    // View: initial window, follow the live bar, page in older history.
    if (md.seriesId() != viewSeries_) {
        viewSeries_ = md.seriesId();
        needsInitialView_ = true;
        lastBarT_ = 0;
    }
    double lastT = xs_.back();
    if (needsInitialView_) {
        xMin_ = lastT - tf_ * 140;
        xMax_ = lastT + tf_ * 12;
        needsInitialView_ = false;
    } else if (lastBarT_ > 0 && lastT > lastBarT_ && xMax_ >= lastBarT_) {
        double d = lastT - lastBarT_;
        xMin_ += d;
        xMax_ += d;
    }
    lastBarT_ = lastT;
    if (xMin_ < xs_.front() + tf_ * 10 && !md.historyExhausted() && !md.loading()) md.loadOlder();

    std::vector<const Ind*> panes;
    for (const auto& in : inds_)
        if (in.pane == ind::Pane::Separate) panes.push_back(&in);
    int rows = 1 + static_cast<int>(panes.size());
    if (static_cast<int>(rowRatios_.size()) != rows) {
        rowRatios_.assign(static_cast<size_t>(rows), 1.0f);
        rowRatios_[0] = rows == 1 ? 1.0f : std::max(1.8f, 3.0f - 0.3f * (rows - 1));
    }

    auto& ps = ImPlot::GetStyle();
    ps.UseLocalTime = s.localTime;

    hoverIdx_ = hoverT_ >= 0 ? static_cast<long>(indexAt(hoverT_)) : -1;
    if (ImPlot::BeginSubplots("##cw_chart", rows, 1, avail, ImPlotSubplotFlags_NoTitle | ImPlotSubplotFlags_NoMenus,
                              rowRatios_.data())) {
        drawMain(md, s, lines, markers, rows == 1);
        for (size_t p = 0; p < panes.size(); ++p) drawPane(md, *panes[p], p + 1 == panes.size());
        ImPlot::EndSubplots();
    }
    hoverT_ = nextHoverT_;
    nextHoverT_ = -1;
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
            for (long j = j0; j + 1 < j1; ++j) {
                size_t a = static_cast<size_t>(j), z = a + 1;
                if (!isNum(la.v[a]) || !isNum(lb.v[a]) || !isNum(la.v[z]) || !isNum(lb.v[z])) continue;
                double xa = xs_[a] + shift * tf_, xz = xs_[z] + shift * tf_;
                ImVec2 p1 = ImPlot::PlotToPixels(xa, la.v[a]), p2 = ImPlot::PlotToPixels(xz, la.v[z]);
                ImVec2 p3 = ImPlot::PlotToPixels(xz, lb.v[z]), p4 = ImPlot::PlotToPixels(xa, lb.v[a]);
                ImU32 col = la.v[a] >= lb.v[a] ? b.colorAbove : b.colorBelow;
                dl->AddQuadFilled(p1, p2, p3, p4, col);
            }
        }
        ImPlot::PopPlotClipRect();
    }

    float halfW = 0;
    {
        ImVec2 a = ImPlot::PlotToPixels(xMin_, 0), b = ImPlot::PlotToPixels(xMax_, 0);
        double pps = (b.x - a.x) / std::max(1.0, xMax_ - xMin_);
        halfW = static_cast<float>(std::max(0.5, tf_ * pps * 0.36));
    }

    char label[48];
    for (size_t k = 0; k < out.lines.size(); ++k) {
        const auto& l = out.lines[k];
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
            case ind::Draw::Step: ImPlot::PlotStairs(label, xp, l.v.data() + j0, count, spec); break;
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
}

void ChartView::drawCrosshair(bool hoveredHere, bool bottom, bool pricePane) {
    ImPlot::PushPlotClipRect();
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    ImVec2 pos = ImPlot::GetPlotPos(), size = ImPlot::GetPlotSize();
    if (hoverT_ >= 0) {
        float x = ImPlot::PlotToPixels(hoverT_, 0).x;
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
    if (bottom && hoverT_ >= 0) {
        std::string t = times_.empty() ? std::string() : fmtTime(times_[indexAt(hoverT_)], ImPlot::GetStyle().UseLocalTime);
        ImPlot::TagX(hoverT_, theme::v4(IM_COL32(70, 78, 92, 255)), "%s", t.c_str());
    }
}

void ChartView::drawMain(MarketData& md, ChartSettings& s, const std::vector<PriceLine>& lines,
                         const std::vector<ChartMarker>& markers, bool bottom) {
    if (!ImPlot::BeginPlot("##main", ImVec2(-1, 0), kPlotFlags)) return;
    auto [i0, i1] = visibleRange();
    dateOnlyLabels_ = i1 > i0 && times_[i1 - 1] - times_[i0] > 3 * 86400.0;
    const bool lineType = s.type == ChartType::Line || s.type == ChartType::StepLine || s.type == ChartType::Area ||
                          s.type == ChartType::Baseline;

    // Visible price range for auto-scaling.
    double lo = INFINITY, hi = -INFINITY, maxVol = 0;
    for (size_t i = i0; i < i1; ++i) {
        const Candle& c = disp_[i];
        if (lineType) {
            lo = std::min(lo, c.c);
            hi = std::max(hi, c.c);
        } else {
            lo = std::min(lo, c.l);
            hi = std::max(hi, c.h);
        }
        maxVol = std::max(maxVol, c.v);
    }
    for (const auto& in : inds_) {
        if (in.pane != ind::Pane::Overlay) continue;
        for (const auto& l : in.out.lines) {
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
    if (!(lo < hi)) {
        double c = disp_.back().c;
        lo = c * 0.99;
        hi = c * 1.01;
    }
    double pad = (hi - lo) * 0.08;
    if (s.showVolume) lo -= (hi - lo) * 0.12;  // leave room for the volume histogram

    ImPlotAxisFlags xf = ImPlotAxisFlags_NoMenus | ImPlotAxisFlags_NoHighlight | (bottom ? 0 : ImPlotAxisFlags_NoTickLabels);
    ImPlot::SetupAxis(ImAxis_X1, nullptr, xf);
    if (indexMode_) ImPlot::SetupAxisFormat(ImAxis_X1, indexTimeFormatter, this);
    else ImPlot::SetupAxisScale(ImAxis_X1, ImPlotScale_Time);
    ImPlot::SetupAxisLinks(ImAxis_X1, &xMin_, &xMax_);
    ImPlot::SetupAxisZoomConstraints(ImAxis_X1, tf_ * 8, tf_ * 30000);
    ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_Opposite | ImPlotAxisFlags_NoMenus | ImPlotAxisFlags_NoSideSwitch);
    ImPlot::SetupAxisFormat(ImAxis_Y1, yFmt_);
    ImPlot::SetupAxisLimits(ImAxis_Y1, lo - pad, hi + pad, s.autoScale ? ImPlotCond_Always : ImPlotCond_Once);
    if (s.showVolume) {
        ImPlot::SetupAxis(ImAxis_Y2, nullptr, ImPlotAxisFlags_NoDecorations | ImPlotAxisFlags_NoHighlight | ImPlotAxisFlags_NoMenus);
        ImPlot::SetupAxisLimits(ImAxis_Y2, 0, std::max(1e-9, maxVol) * 5.5, ImPlotCond_Always);
    }
    ImPlot::SetupFinish();

    const auto X = [](double t) { return ImPlot::PlotToPixels(t, 0, ImAxis_X1, ImAxis_Y1).x; };
    const auto Y = [](double p) { return ImPlot::PlotToPixels(0, p, ImAxis_X1, ImAxis_Y1).y; };
    double pps = (X(xMax_) - X(xMin_)) / std::max(1.0, xMax_ - xMin_);
    float halfW = static_cast<float>(std::max(0.5, tf_ * pps * (indexMode_ ? 0.46 : 0.36)));
    const float fullHalfW = static_cast<float>(std::max(0.5, tf_ * pps * 0.48));
    ImVec2 plotPos = ImPlot::GetPlotPos(), plotSize = ImPlot::GetPlotSize();

    ImPlot::PushPlotClipRect();
    ImDrawList* dl = ImPlot::GetPlotDrawList();

    // Volume histogram on the hidden second axis.
    if (s.showVolume) {
        float base = ImPlot::PlotToPixels(0, 0, ImAxis_X1, ImAxis_Y2).y;
        for (size_t i = i0; i < i1; ++i) {
            const Candle& c = indexMode_ ? disp_[i] : md.candles()[i];  // real candle colors unless Renko
            float x = X(xs_[i]);
            float y = ImPlot::PlotToPixels(0, c.v, ImAxis_X1, ImAxis_Y2).y;
            dl->AddRectFilled(ImVec2(x - halfW, y), ImVec2(x + halfW, base),
                              c.c >= c.o ? IM_COL32(38, 194, 129, 55) : IM_COL32(240, 82, 82, 55));
        }
    }
    ImPlot::PopPlotClipRect();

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
        case ChartType::Bars: {
            for (size_t i = i0; i < i1; ++i) {
                const Candle& c = disp_[i];
                bool up = c.c >= c.o;
                ImU32 col = up ? theme::kUp : theme::kDown;
                if (s.type == ChartType::HollowCandles && i > 0) col = c.c >= disp_[i - 1].c ? theme::kUp : theme::kDown;
                float x = X(xs_[i]);
                float yh = Y(c.h), yl = Y(c.l), yo = Y(c.o), yc = Y(c.c);
                float hw = halfW;
                if (s.type == ChartType::VolumeCandles) {
                    // Body width follows volume: the heaviest visible bar gets a full slot.
                    double share = maxVol > 0 ? c.v / maxVol : 1.0;
                    hw = std::max(0.75f, fullHalfW * static_cast<float>(std::clamp(share, 0.1, 1.0)));
                }
                if (s.type == ChartType::Bars) {
                    dl->AddLine(ImVec2(x, yh), ImVec2(x, yl), col, 1.5f);
                    dl->AddLine(ImVec2(x - halfW, yo), ImVec2(x, yo), col, 1.5f);
                    dl->AddLine(ImVec2(x, yc), ImVec2(x + halfW, yc), col, 1.5f);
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
    dashedH(dl, plotPos.x, plotPos.x + plotSize.x, Y(lastPx), withAlpha(lastCol, 170), 2, 3);
    ImPlot::PopPlotClipRect();
    for (const auto& pl : lines) ImPlot::TagY(pl.price, theme::v4(pl.color), yFmt_, pl.price);
    ImPlot::TagY(lastPx, theme::v4(lastCol), yFmt_, lastPx);

    bool hovered = ImPlot::IsPlotHovered();
    if (hovered) {
        nextHoverT_ = xs_[indexAt(ImPlot::GetPlotMousePos().x)];
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) needsInitialView_ = true;
    }
    drawCrosshair(hovered, bottom, true);

    // Legend: symbol, OHLC of the hovered (or last) bar, overlay values.
    ImPlot::PushPlotClipRect();
    dl = ImPlot::GetPlotDrawList();
    size_t idx = hoverIdx_ >= 0 && static_cast<size_t>(hoverIdx_) < disp_.size() ? static_cast<size_t>(hoverIdx_)
                                                                                   : disp_.size() - 1;
    const Candle& c = disp_[idx];
    double prev = idx > 0 ? disp_[idx - 1].c : c.o;
    double chg = prev != 0 ? (c.c - prev) / prev * 100 : 0;
    ImU32 cc = c.c >= c.o ? theme::kUp : theme::kDown;
    float lh = ImGui::GetTextLineHeightWithSpacing();
    TextRun r{dl, ImVec2(plotPos.x + 8, plotPos.y + 6)};
    r.put(md.symbol(), theme::kText);
    r.put("  " + std::string(md.timeframe().label) + "  " + categoryLabel(md.category()), theme::kTextDim);
    if (indexMode_) r.put("  Renko box " + fmt(renkoBox_, priceDecimals_), theme::kTextDim);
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
    for (const auto& in : inds_) {
        if (in.pane != ind::Pane::Overlay) continue;
        TextRun t{dl, ImVec2(plotPos.x + 8, y)};
        t.put(ind::label(in.inst), in.inst.color);
        for (const auto& l : in.out.lines) {
            long j = static_cast<long>(idx) - l.shift;
            double v = j >= 0 && static_cast<size_t>(j) < l.v.size() ? l.v[static_cast<size_t>(j)] : kNaN;
            t.put("  " + (isNum(v) ? fmt(v, pd) : std::string("-")), l.color);
        }
        y += lh;
    }
    if (md.loading()) {
        const char* msg = "loading history...";
        ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(ImVec2(plotPos.x + plotSize.x - ts.x - 10, plotPos.y + 6), theme::kTextDim, msg);
    }
    ImPlot::PopPlotClipRect();
    ImPlot::EndPlot();
}

void ChartView::drawPane(const MarketData& md, const Ind& in, bool bottom) {
    (void)md;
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

    ImPlotAxisFlags xf = ImPlotAxisFlags_NoMenus | ImPlotAxisFlags_NoHighlight | (bottom ? 0 : ImPlotAxisFlags_NoTickLabels);
    ImPlot::SetupAxis(ImAxis_X1, nullptr, xf);
    if (indexMode_) ImPlot::SetupAxisFormat(ImAxis_X1, indexTimeFormatter, this);
    else ImPlot::SetupAxisScale(ImAxis_X1, ImPlotScale_Time);
    ImPlot::SetupAxisLinks(ImAxis_X1, &xMin_, &xMax_);
    ImPlot::SetupAxisZoomConstraints(ImAxis_X1, tf_ * 8, tf_ * 30000);
    ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_Opposite | ImPlotAxisFlags_NoMenus | ImPlotAxisFlags_NoSideSwitch);
    ImPlot::SetupAxisFormat(ImAxis_Y1, compactFormatter);
    ImPlot::SetupAxisLimits(ImAxis_Y1, lo - pad, hi + pad, ImPlotCond_Always);
    ImPlot::SetupFinish();

    ImVec2 plotPos = ImPlot::GetPlotPos(), plotSize = ImPlot::GetPlotSize();
    ImPlot::PushPlotClipRect();
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    for (double lv : out.levels) {
        float y = ImPlot::PlotToPixels(0, lv).y;
        dashedH(dl, plotPos.x, plotPos.x + plotSize.x, y, theme::kLevel);
    }
    ImPlot::PopPlotClipRect();

    drawLines(out, i0, i1, in.inst.uid);

    bool hovered = ImPlot::IsPlotHovered();
    if (hovered) {
        nextHoverT_ = xs_[indexAt(ImPlot::GetPlotMousePos().x)];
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
