// Strategy Lab window: backtest, rank, inspect and trade strategies.
#include <imgui.h>
#include <implot.h>
#include <misc/imgui_stdlib.h>

#include <algorithm>
#include <cmath>

#include "app/app.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

namespace {
constexpr int kBarChoices[] = {1000, 2000, 3000, 5000, 10000};
}

bt::BarSource App::chartBarSource() const {
    bt::BarSource s;
    if (cfg_.chart.type == ChartType::HeikinAshi) {
        s.kind = bt::BarSource::Kind::HeikinAshi;
    } else if (cfg_.chart.type == ChartType::Renko) {
        s.kind = bt::BarSource::Kind::Renko;
        s.renkoBox = chart_.renkoBox();
    } else if (cfg_.chart.type == ChartType::VolumeCandles && cfg_.chart.volumeEqual) {
        s.kind = bt::BarSource::Kind::Volume;
        s.barVolume = chart_.barVolume();
    } else if (cfg_.chart.type == ChartType::Pulse) {
        s.kind = bt::BarSource::Kind::Pulse;
        s.pulseUnit = chart_.pulseUnit();
    }
    return s;
}

void App::startLab() {
    if (lab_.busy()) return;
    bt::LabRequest req;
    req.source = chartBarSource();
    if (req.source.kind == bt::BarSource::Kind::Renko && req.source.renkoBox <= 0) {
        labNotice_ = "The Renko chart has no box size yet: wait until it shows bricks.";
        return;
    }
    if (req.source.kind == bt::BarSource::Kind::Volume && req.source.barVolume <= 0) {
        labNotice_ = "The volume candles chart has no volume per candle yet: wait until it shows candles.";
        return;
    }
    if (req.source.kind == bt::BarSource::Kind::Pulse && req.source.pulseUnit <= 0) {
        labNotice_ = "The Pulse chart has no candle size yet: wait until it shows candles.";
        return;
    }
    req.marketRest = bybit::endpointsFor(cfg_.env).marketRest;
    req.category = md_.category();
    req.symbol = md_.symbol();
    req.tf = md_.timeframe();
    req.bars = labBars_;
    // Reuse the chart's candles when there are enough (closed bars only).
    const auto& c = md_.candles();
    if (c.size() > static_cast<size_t>(labBars_)) req.candles.assign(c.end() - labBars_ - 1, c.end() - 1);
    req.aiRounds = cfg_.aiEnabled ? labRounds_ : 0;  // AI off: built-in strategies only
    req.ai = aiRequest(cfg_);
    req.aiName = aiName(cfg_);
    req.snapshot = marketSnapshot();
    req.idea = labIdea_;
    lab_.start(std::move(req));
    labResult_.reset();
    labNotice_.clear();
    logInfo("Strategy Lab started for " + md_.symbol() + " " + md_.timeframe().label);
}

void App::pollLab() {
    auto res = lab_.take();
    if (!res) return;
    labResult_ = std::move(*res);
    labSelected_ = 0;
    labTimes_.clear();
    for (const auto& k : labResult_->candles) labTimes_.push_back(k.t);
    if (!labResult_->error.empty()) logError(labResult_->error);
    else logInfo("Strategy Lab finished: " + std::to_string(labResult_->entries.size()) + " strategies tested");
}

bool App::labMatchesChart() const {
    return labResult_ && labResult_->error.empty() && labResult_->symbol == md_.symbol() &&
           labResult_->timeframe == md_.timeframe().label && labResult_->category == md_.category();
}

void App::appendLabOverlay(StrategyOverlay& o) const {
    if (!cfg_.chart.showBacktestTrades || !labMatchesChart()) return;
    if (labSelected_ < 0 || labSelected_ >= static_cast<int>(labResult_->entries.size())) return;
    const auto& trades = labResult_->entries[static_cast<size_t>(labSelected_)].result.trades;
    for (size_t i = 0; i < trades.size(); ++i) {
        const auto& t = trades[i];
        ExampleTrade e;
        e.isLong = t.isLong;
        e.entryTime = t.entryTime;
        e.entryPrice = t.entry;
        e.stopLoss = t.stop;
        e.takeProfit = t.target > 0 ? t.target : t.entry;
        e.exitTime = t.exitTime;
        e.exitPrice = t.exit;
        e.result = t.pnl > 0 ? 1 : -1;
        char r[24];
        std::snprintf(r, sizeof(r), "%+.1fR", t.r);
        e.label = "#" + std::to_string(i + 1) + " " + (t.isLong ? "L " : "S ") + r;
        o.trades.push_back(e);
    }
}

void App::startRunner() {
    if (!labMatchesChart()) return;
    const auto& e = labResult_->entries[static_cast<size_t>(labSelected_)];
    autopilot_.disable("a backtested strategy is now trading");
    stopAuto("a Strategy Lab strategy is now trading");
    runner_.start(e.spec, md_, broker_->account().equity, runnerEnterNow_, labResult_->source);
    labNotice_ = "Running \"" + e.spec.name + "\" on " + envLabel(cfg_.env) + ".";
}

void App::drawLabWindow() {
    if (!showLab_) return;
    ImVec2 vs = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(std::min(980.0f, vs.x * 0.96f), std::min(760.0f, vs.y * 0.92f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Strategy Lab", &showLab_)) {
        ImGui::End();
        return;
    }
    keepWindowOnScreen();
    // ---- Setup ----
    ImGui::Text("Market: %s %s (%s)", md_.symbol().c_str(), md_.timeframe().label, categoryLabel(md_.category()));
    ImGui::SameLine();
    ImGui::TextDisabled("- change it on the chart");
    {
        bt::BarSource src = chartBarSource();
        ImGui::Text("Backtest bars: %s", src.kind == bt::BarSource::Kind::Renko && src.renkoBox <= 0 ? "Renko (waiting for the chart's box)"
                                         : src.kind == bt::BarSource::Kind::Volume && src.barVolume <= 0
                                             ? "volume candles (waiting for the chart's volume)"
                                         : src.kind == bt::BarSource::Kind::Pulse && src.pulseUnit <= 0
                                             ? "pulse candles (waiting for the chart's size)"
                                             : src.label().c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("(%s chart%s)", chartTypeName(cfg_.chart.type),
                            src.plain() && cfg_.chart.type != ChartType::Candles ? ": it draws these same candles" : "");
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(480);
            ImGui::TextUnformatted(src.explanation().c_str());
            ImGui::TextDisabled("Change the chart type to backtest on other bars.");
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    ImGui::BeginDisabled(lab_.busy());
    ImGui::SetNextItemWidth(150);
    if (ImGui::BeginCombo("History", (std::to_string(labBars_) + " bars").c_str())) {
        for (int b : kBarChoices)
            if (ImGui::Selectable((std::to_string(b) + " bars").c_str(), b == labBars_)) labBars_ = b;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    const char* rounds[] = {"Built-in strategies only", "+ 1 round of AI ideas", "+ 2 rounds (AI refines its ideas)"};
    ImGui::SetNextItemWidth(260);
    ImGui::BeginDisabled(!cfg_.aiEnabled);
    if (!cfg_.aiEnabled) {
        int none = 0;
        const char* off[] = {"Built-in strategies only (AI is off)"};
        ImGui::Combo("##rounds", &none, off, 1);
    } else {
        ImGui::Combo("##rounds", &labRounds_, rounds, 3);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The AI (%s) sees the best built-in results and proposes strategies to beat them.\n"
                          "Each round is one AI request and can take a few minutes.",
                          aiName(cfg_).c_str());
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##idea", "Optional: what you want, e.g. \"trend following\", \"only longs\", \"few trades\"",
                             &labIdea_);
    ImGui::EndDisabled();

    if (lab_.busy()) {
        ImGui::ProgressBar(lab_.progress(), ImVec2(-90, 0), lab_.status().c_str());
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(-1, 0))) lab_.cancel();
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(IM_COL32(88, 60, 140, 255)));
        if (ImGui::Button("Find the best strategy", ImVec2(-1, ImGui::GetFrameHeight() * 1.3f))) startLab();
        ImGui::PopStyleColor();
    }

    // ---- Running strategy ----
    if (runner_.running() || !runner_.log().empty()) {
        ImGui::SeparatorText("Trading");
        if (runner_.running()) {
            ImGui::TextColored(theme::v4(theme::kUp), "RUNNING");
            ImGui::SameLine();
            ImGui::TextWrapped("\"%s\" on %s %s (%s): %s", runner_.spec().name.c_str(), runner_.symbol().c_str(),
                               kTimeframes[static_cast<size_t>(runner_.tfIndex())].label, envLabel(cfg_.env),
                               runner_.status().c_str());
            if (ImGui::Button("Stop trading this strategy")) runner_.stop("stopped by you");
        } else {
            ImGui::TextDisabled("Strategy trading is off. %s", runner_.status().c_str());
        }
        const auto& log = runner_.log();
        for (size_t i = log.size() > 4 ? log.size() - 4 : 0; i < log.size(); ++i) ImGui::TextDisabled("%s", log[i].c_str());
    }

    if (!labResult_) {
        if (!lab_.busy()) {
            ImGui::Spacing();
            ImGui::TextWrapped(
                "The lab backtests about 100 built-in strategy variants on this market's history, then (optionally) "
                "asks %s to design better ones, and backtests those too.\n\n"
                "How results are judged: strategies are ranked on the development part of the history (the first "
                "80%%) only. To count as 'validated' a strategy must (1) make money with at least 20 trades and in at "
                "least 3 of 4 periods of the development part, (2) have an edge bigger than the best any built-in "
                "strategy reaches on shuffled prices, where every pattern is luck, (3) stay profitable when its "
                "settings are nudged, and (4) still make money on the last 20%% of the data, which played no part in "
                "choosing it.\n\n"
                "Fees (0.055%% per side), slippage (more on volatile bars) and Bybit's real funding payments are "
                "included. Past results do not guarantee future results.",
                aiName(cfg_).c_str());
        }
        ImGui::End();
        return;
    }
    const auto& R = *labResult_;
    if (!R.error.empty()) {
        ImGui::TextColored(theme::v4(theme::kDown), "%s", R.error.c_str());
        ImGui::End();
        return;
    }

    // ---- Results ----
    ImGui::SeparatorText("Results");
    ImGui::TextWrapped("%s %s: %zu bars, %s to %s. Tested %d built-in + %d AI strategies. Buy and hold: %+.1f%% "
                       "(development %+.1f%%, holdout %+.1f%%).",
                       R.symbol.c_str(), R.timeframe.c_str(), R.candles.size(), fmtTime(R.candles.front().t, true).c_str(),
                       fmtTime(R.candles.back().t, true).c_str(), R.libraryCount, R.aiCount, R.buyHoldPct,
                       R.buyHoldTrainPct, R.buyHoldTestPct);
    ImGui::TextDisabled("Luck bar: shuffled prices reach an edge of t=%.2f. Costs: fees, slippage%s.", R.luckThreshold,
                        R.fundingIncluded ? " and real funding" : " (no funding history)");
    if (!R.source.plain()) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kTextDim));
        ImGui::TextWrapped("Signals were read on %zu %s; orders filled at real prices (the next real candle's open), "
                           "with stops and targets checked on real highs and lows.",
                           R.signalBars, R.source.label().c_str());
        ImGui::PopStyleColor();
    }
    if (!(chartBarSource() == R.source))
        ImGui::TextColored(theme::v4(theme::kWarn), "These results are for %s; the chart now shows other bars. "
                           "Trading it still uses %s.", R.source.label().c_str(), R.source.label().c_str());
    if (R.aiTokens > 0 || R.aiCost > 0)
        ImGui::TextDisabled("AI usage: %s%s", R.aiCost > 0 ? ("$" + fmt(R.aiCost, 4) + " ").c_str() : "",
                            R.aiTokens > 0 ? (std::to_string(R.aiTokens) + " tokens").c_str() : "");
    if (!R.warnings.empty() && ImGui::CollapsingHeader(("Notes (" + std::to_string(R.warnings.size()) + ")").c_str())) {
        for (const auto& w : R.warnings) ImGui::BulletText("%s", w.c_str());
    }
    if (!R.aiNotes.empty() && ImGui::CollapsingHeader((aiName(cfg_) + "'s reasoning").c_str()))
        ImGui::TextWrapped("%s", R.aiNotes.c_str());

    float tableH = std::max(140.0f, ImGui::GetContentRegionAvail().y * 0.42f);
    ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV |
                         ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_Resizable;
    if (ImGui::BeginTable("##lab", 10, tf, ImVec2(0, tableH))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 28);
        ImGui::TableSetupColumn("Strategy", ImGuiTableColumnFlags_WidthStretch, 4.0f);
        ImGui::TableSetupColumn("By", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Trades", ImGuiTableColumnFlags_WidthStretch, 0.7f);
        ImGui::TableSetupColumn("Win", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        ImGui::TableSetupColumn("Dev", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Edge t", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        ImGui::TableSetupColumn("Holdout", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Max DD", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("Valid", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        ImGui::TableHeadersRow();
        auto pct = [](double v) {
            ImGui::TextColored(theme::v4(v > 0.05 ? theme::kUp : v < -0.05 ? theme::kDown : theme::kTextDim), "%+.1f%%", v);
        };
        for (size_t i = 0; i < R.entries.size(); ++i) {
            const auto& e = R.entries[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%zu", i + 1);
            ImGui::TableNextColumn();
            if (ImGui::Selectable(e.spec.name.c_str(), labSelected_ == static_cast<int>(i),
                                  ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
                labSelected_ = static_cast<int>(i);
            ImGui::TableNextColumn();
            if (e.round > 0) ImGui::TextColored(theme::v4(IM_COL32(190, 150, 255, 255)), "%s", e.spec.source.c_str());
            else ImGui::TextDisabled("built-in");
            ImGui::TableNextColumn();
            ImGui::Text("%d", e.result.all.trades);
            ImGui::TableNextColumn();
            ImGui::Text("%.0f%%", e.result.all.winRate);
            ImGui::TableNextColumn();
            pct(e.result.train.netPct);
            ImGui::TableNextColumn();
            ImGui::TextColored(theme::v4(e.result.beatsLuck ? theme::kUp : theme::kTextDim), "%.2f", e.result.train.tStat);
            ImGui::TableNextColumn();
            pct(e.result.test.netPct);
            ImGui::TableNextColumn();
            ImGui::Text("%.1f%%", e.result.all.maxDrawdownPct);
            ImGui::TableNextColumn();
            if (e.result.validated) ImGui::TextColored(theme::v4(theme::kUp), "yes");
            else ImGui::TextDisabled("no");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    labSelected_ = std::clamp(labSelected_, 0, static_cast<int>(R.entries.size()) - 1);
    const auto& sel = R.entries[static_cast<size_t>(labSelected_)];
    const auto& res = sel.result;

    ImGui::BeginChild("##labdetail", ImVec2(0, 0));
    ImGui::PushFont(fonts_.bold, 0.0f);
    ImGui::TextWrapped("#%d  %s", labSelected_ + 1, sel.spec.name.c_str());
    ImGui::PopFont();
    ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(res.validated ? theme::kUp : theme::kWarn));
    ImGui::TextWrapped("%s%s", res.validated ? "" : "Not validated: ", res.verdict.c_str());
    ImGui::PopStyleColor();
    if (!res.foldNet.empty()) {
        std::string folds;
        for (double f : res.foldNet) folds += (folds.empty() ? "" : ", ") + std::string(f >= 0 ? "+" : "") + fmt(f, 1) + "%";
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kTextDim));
        ImGui::TextWrapped("Development periods: %s.  Nudged settings: %s.", folds.c_str(),
                           res.robustShare < 0 ? "not checked (failed earlier)"
                                               : (fmt(res.robustShare * 100, 0) + "% profitable, median " +
                                                  fmt(res.robustMedian, 1) + "%").c_str());
        ImGui::PopStyleColor();
    }

    // Actions.
    bool matches = labMatchesChart();
    bool canTrade = matches && md_.category() == Category::Linear;
    ImGui::Checkbox("Show its trades on the chart", &cfg_.chart.showBacktestTrades);
    ImGui::SameLine();
    if (ImGui::SmallButton("Jump to the last trade") && !res.trades.empty()) {
        const auto& t = res.trades.back();
        chart_.focusTime(t.entryTime, t.exitTime);
    }
    int sig = matches ? bt::Runner::signalNow(sel.spec, md_, R.source) : 0;
    ImGui::Text("Signal on the last closed bar:");
    ImGui::SameLine();
    if (sig > 0) ImGui::TextColored(theme::v4(theme::kUp), "LONG");
    else if (sig < 0) ImGui::TextColored(theme::v4(theme::kDown), "SHORT");
    else ImGui::TextDisabled("none");
    ImGui::Checkbox("Enter right away if the last closed bar has a signal", &runnerEnterNow_);

    ImGui::BeginDisabled(!canTrade);
    std::string label = std::string("Trade it on ") + envLabel(cfg_.env);
    ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(cfg_.env == TradeEnv::Live ? IM_COL32(150, 50, 50, 255)
                                                                                 : IM_COL32(40, 120, 90, 255)));
    if (ImGui::Button(label.c_str(), ImVec2(260, 0))) {
        if (cfg_.env == TradeEnv::Live) {
            armRunnerOpen_ = true;
        } else {
            startRunner();
        }
    }
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    if (!canTrade && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Open the %s %s USDT Perpetual chart to trade this strategy", R.symbol.c_str(), R.timeframe.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("Orders go through the autopilot's risk limits (Autopilot tab).");
    if (!labNotice_.empty()) ImGui::TextColored(theme::v4(theme::kUp), "%s", labNotice_.c_str());

    // Stats.
    if (ImGui::BeginTable("##stats", 3, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn("");
        ImGui::TableSetupColumn("Development (first 80%)");
        ImGui::TableSetupColumn("Holdout (last 20%, never used to choose)");
        ImGui::TableHeadersRow();
        auto row = [&](const char* name, auto fn) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", name);
            ImGui::TableNextColumn();
            fn(res.train);
            ImGui::TableNextColumn();
            fn(res.test);
        };
        row("Net result", [](const bt::Stats& s) {
            ImGui::TextColored(theme::v4(s.netPct >= 0 ? theme::kUp : theme::kDown), "%+.1f%%", s.netPct);
        });
        row("Trades", [](const bt::Stats& s) { ImGui::Text("%d (%d won, %.0f%%)", s.trades, s.wins, s.winRate); });
        row("Average trade", [](const bt::Stats& s) { ImGui::Text("%+.2fR (t=%.2f)", s.avgR, s.tStat); });
        row("Profit factor", [](const bt::Stats& s) { ImGui::Text("%.2f", s.profitFactor); });
        row("Max drawdown", [](const bt::Stats& s) { ImGui::Text("%.1f%%", s.maxDrawdownPct); });
        ImGui::EndTable();
    }

    // Equity curve vs buy and hold.
    if (!labTimes_.empty() && res.equity.size() == labTimes_.size() &&
        ImPlot::BeginPlot("##equity", ImVec2(-1, 190), ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect | ImPlotFlags_NoMouseText)) {
        ImPlot::SetupAxis(ImAxis_X1, nullptr, ImPlotAxisFlags_NoMenus);
        ImPlot::SetupAxisScale(ImAxis_X1, ImPlotScale_Time);
        ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_AutoFit | ImPlotAxisFlags_NoMenus | ImPlotAxisFlags_Opposite);
        ImPlot::SetupAxisLimits(ImAxis_X1, labTimes_.front(), labTimes_.back(), ImPlotCond_Always);
        ImPlot::SetupLegend(ImPlotLocation_NorthWest);
        std::vector<double> hold(R.candles.size());
        double c0 = R.candles.front().o;
        for (size_t i = 0; i < R.candles.size(); ++i) hold[i] = 10000 * R.candles[i].c / c0;
        ImPlotSpec hs;
        hs.LineColor = theme::v4(theme::kTextDim);
        ImPlot::PlotLine("Buy and hold", labTimes_.data(), hold.data(), static_cast<int>(hold.size()), hs);
        ImPlotSpec es;
        es.LineColor = theme::v4(IM_COL32(190, 150, 255, 255));
        es.LineWeight = 2.0f;
        ImPlot::PlotLine("Strategy", labTimes_.data(), res.equity.data(), static_cast<int>(res.equity.size()), es);
        double split = labTimes_[std::min(res.splitBar, labTimes_.size() - 1)];
        ImPlotSpec ss;
        ss.LineColor = theme::v4(theme::kWarn);
        ss.Flags = ImPlotItemFlags_NoLegend;
        ImPlot::PlotInfLines("##split", &split, 1, ss);
        ImPlot::PlotText("holdout", split, ImPlot::GetPlotLimits().Y.Max, ImVec2(42, 10));
        ImPlot::EndPlot();
    }

    ImGui::SeparatorText("Rules");
    ImGui::TextWrapped("%s", bt::describe(sel.spec).c_str());
    if (ImGui::SmallButton("Copy rules as JSON")) ImGui::SetClipboardText(bt::toJson(sel.spec).dump(2).c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("Use as AI autopilot notes")) {
        cfg_.claude.extraInstructions = "Trade this backtested strategy:\n" + bt::describe(sel.spec);
        labNotice_ = "Copied the rules to Autopilot > strategy notes.";
    }

    if (!res.trades.empty()) {
        ImGui::SeparatorText("Recent trades");
        int pd = md_.currentInstrument() ? decimalsOf(md_.currentInstrument()->tickSizeStr) : 2;
        if (ImGui::BeginTable("##trades", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            for (const char* h : {"Entry", "Side", "Entry price", "Exit", "Result", "Why"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            size_t from = res.trades.size() > 30 ? res.trades.size() - 30 : 0;
            for (size_t i = res.trades.size(); i-- > from;) {
                const auto& t = res.trades[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable(fmtTime(t.entryTime, cfg_.chart.localTime).c_str(), false,
                                      ImGuiSelectableFlags_SpanAllColumns))
                    chart_.focusTime(t.entryTime, t.exitTime);
                ImGui::TableNextColumn();
                ImGui::TextColored(theme::v4(t.isLong ? theme::kUp : theme::kDown), t.isLong ? "Long" : "Short");
                ImGui::TableNextColumn();
                ImGui::Text("%s", fmt(t.entry, pd).c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%s", fmt(t.exit, pd).c_str());
                ImGui::TableNextColumn();
                ImGui::TextColored(theme::v4(t.pnl >= 0 ? theme::kUp : theme::kDown), "%+.2fR", t.r);
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", t.reason.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

}  // namespace cw
