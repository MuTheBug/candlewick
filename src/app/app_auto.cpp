// Auto Trader window: scan many pairs, see the suggestions, trade them.
#include <imgui.h>
#include <misc/imgui_stdlib.h>

#include <algorithm>
#include <filesystem>

#include "app/app.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

namespace {
// TextColored does not wrap; long status lines must.
void wrappedColored(ImU32 color, const std::string& text) {
    ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(color));
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}
const char* kSizing[] = {"Conservative (1/4 Kelly)", "Balanced (1/2 Kelly)", "Aggressive (full Kelly)"};
const char* kModeHelp[] = {
    "The backtested rules of each pair decide every trade. No AI while trading.",
    "The rules find the trades; the AI looks at each signal with the chart and the news first and may skip or "
    "shrink it. One AI request per signal.",
    "The AI decides on every bar close for every pair, guided by the pair's backtested rules and the news. "
    "One AI request per pair per bar: can be slow and costly on short timeframes.",
};
}  // namespace

bt::ScanSettings App::scanSettingsFromConfig() const { return scanSettingsFrom(cfg_); }

void App::startAutoTrader() {
    stopAuto("");
    autopilot_.disable("the Auto Trader took over");
    runner_.stop("the Auto Trader took over");
    auto_ = std::make_unique<AutoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_);
    auto_->start();
    logInfo(std::string("Auto Trader started on ") + envLabel(cfg_.env));
}

void App::stopAuto(const std::string& reason) {
    if (!auto_) return;
    if (auto_->running() && !reason.empty()) logInfo("Auto Trader stopped: " + reason);
    autoLast_ = auto_->status();
    auto_->stop();
    auto_.reset();
}

void App::drawAutoWindow() {
    if (auto res = scanner_.take()) scanResult_ = std::move(*res);
    if (!showAuto_) return;
    ImVec2 vs = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(std::min(1000.0f, vs.x * 0.96f), std::min(780.0f, vs.y * 0.92f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Auto Trader", &showAuto_)) {
        ImGui::End();
        return;
    }
    keepWindowOnScreen();
    const bool running = auto_ && auto_->running();
    AutoStatus st = auto_ ? auto_->status() : autoLast_;
    auto& a = cfg_.autoTrade;
    auto& lim = cfg_.autopilot.limits;

    // ---- Header ----
    if (running) {
        badge("RUNNING", theme::kUp);
        ImGui::SameLine();
        badge(envLabel(st.env), envColor(st.env));
        ImGui::SameLine();
        ImGui::TextWrapped("%s", st.phase.c_str());
        if (st.account.valid) {
            double day = st.dayStartEquity > 0 ? st.account.equity - st.dayStartEquity : 0;
            ImGui::Text("Equity %s USDT   today %s%s   trades today %d%s", fmt(st.account.equity, 2).c_str(),
                        day >= 0 ? "+" : "", fmt(day, 2).c_str(), st.tradesToday,
                        st.haltedToday ? "   DAILY LOSS LIMIT HIT - no new trades today" : "");
        }
        if (st.highWater > 0) {
            ImU32 c = st.drawdownStop ? theme::kDown : st.riskScale < 1 ? IM_COL32(230, 170, 60, 255) : theme::kTextDim;
            wrappedColored(c, "Drawdown " + fmt(st.drawdownPct, 1) + "% from the high of " + fmt(st.highWater, 2) +
                                  " USDT - risk per trade x" + fmt(st.riskScale, 2) +
                                  (st.drawdownStop ? "   DRAWDOWN STOP: no new trades" : ""));
            if (st.drawdownStop || st.riskScale < 1) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Reset high-water mark")) auto_->resetHighWater();
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Starts measuring the drawdown from the current equity again,\n"
                                      "which lifts the risk cut and the drawdown stop. Do this only after\n"
                                      "you have looked at what went wrong.");
            }
        }
        if (a.mode != AutoMode::Rules) {
            const AiValue& v = st.aiValue;
            char buf[320];
            if (a.mode == AutoMode::RulesAiCheck && v.signals > 0) {
                std::snprintf(buf, sizeof(buf),
                              "AI check value: %d signals followed on paper - rules alone %+.2fR, with the AI %+.2fR (%d skipped)",
                              v.signals, v.rulesR, v.withAiR, v.skipped);
                wrappedColored(v.withAiR >= v.rulesR ? theme::kUp : theme::kDown, buf);
            } else if (a.mode == AutoMode::AiDecides && (v.aiTrades > 0 || v.signals > 0)) {
                std::snprintf(buf, sizeof(buf),
                              "AI value: the AI's %d closed trades made %+.2fR; the rules alone, followed on paper, made %+.2fR over %d trades",
                              v.aiTrades, v.aiTradesR, v.rulesR, v.signals);
                wrappedColored(v.aiTradesR >= v.rulesR ? theme::kUp : theme::kDown, buf);
            } else {
                wrappedColored(theme::kTextDim, "AI value: measured once rule signals have played out (each one is followed on paper).");
            }
        }
        if (st.nextScanAt > 0)
            ImGui::TextDisabled("Next scan in %s h. AI usage: %s", fmt(std::max(0.0, st.nextScanAt - nowSeconds()) / 3600.0, 1).c_str(),
                                st.aiCost > 0 ? ("$" + fmt(st.aiCost, 4)).c_str()
                                              : (std::to_string(st.aiTokens) + " tokens").c_str());
        ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(IM_COL32(150, 50, 50, 255)));
        if (ImGui::Button("Stop auto trading", ImVec2(220, 0))) stopAuto("stopped by you");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("Rescan now")) auto_->requestRescan();
        bool anyPaused = std::any_of(st.slots.begin(), st.slots.end(), [](const AutoSlot& s) { return s.paused; });
        if (anyPaused) {
            ImGui::SameLine();
            if (ImGui::Button("Resume paused pairs")) auto_->resumePair("*");
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Open positions keep their stop-loss and take-profit when stopped.%s",
                            st.alertsOn ? " Telegram alerts on." : "");
    } else {
        ImGui::TextWrapped(
            "Scans the most liquid USDT perpetuals (or your list), backtests every built-in strategy on each, "
            "lets %s review the results with the latest news, picks the best pairs and trades them on %s. It "
            "rescans every %s h and rotates pairs.",
            aiName(cfg_).c_str(), envLabel(cfg_.env), fmt(a.rescanHours, 0).c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kTextDim));
        ImGui::TextWrapped(
            "A strategy is only traded if it passes every check: profitable in most periods of the development "
            "data, an edge bigger than what shuffled prices give by luck, still profitable with nudged settings, "
            "and profitable on the last 20%% of the data it was never chosen on. Real funding, fees and slippage "
            "are charged. Often no pair passes: then nothing is traded.");
        if (std::filesystem::exists(AutoTrader::statePath(cfg_.env)))
            ImGui::TextWrapped("Saved state from the last run found: starting continues with its pairs, open trades and records.");
        ImGui::PopStyleColor();
    }

    // ---- Settings ----
    if (devScanStarted_) ImGui::SetNextItemOpen(false, ImGuiCond_Always);  // dev screenshots: room for the results
    if (ImGui::CollapsingHeader("Settings", running ? 0 : ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::BeginDisabled(running || scanner_.busy());
        int mode = static_cast<int>(a.mode);
        const char* modes[] = {autoModeName(AutoMode::Rules), autoModeName(AutoMode::RulesAiCheck), autoModeName(AutoMode::AiDecides)};
        ImGui::SetNextItemWidth(-1);
        if (ImGui::Combo("##mode", &mode, modes, 3)) a.mode = static_cast<AutoMode>(mode);
        ImGui::TextDisabled("%s", kModeHelp[mode]);

        float w = 150;
        ImGui::Checkbox("Search every timeframe (30m to 12h)", &a.allTimeframes);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Each pair is tested on 30m, 1h, 2h, 4h, 6h and 12h and trades on the timeframe\n"
                              "where its best strategy is. The luck bar is measured with the same wide search,\n"
                              "so looking harder does not let more luck through.");
        ImGui::SameLine(0, 24);
        ImGui::TextUnformatted("Bars:");
        ImGui::SameLine();
        ImGui::BeginDisabled();
        bool candlesAlways = true;
        ImGui::Checkbox("Candles", &candlesAlways);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Checkbox("Heikin-Ashi", &a.searchHeikinAshi);
        ImGui::SameLine();
        ImGui::Checkbox("Renko", &a.searchRenko);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Also read signals on Renko bricks (box = ATR 14 of the history, like the chart's\n"
                              "default; it stays fixed while the pair is traded) and Heikin-Ashi candles.\n"
                              "Orders always fill at real prices. The luck bar includes these searches.");
        ImGui::SameLine();
        ImGui::Checkbox("Volume candles", &a.searchVolume);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Also read signals on equal-volume candles: each closes once an average candle's\n"
                              "volume (USDT) has traded, so quiet hours merge and busy hours stand alone, like the\n"
                              "chart's Volume candles with 'Equal volume'. The volume stays fixed while the pair\n"
                              "is traded. Orders always fill at real prices. The luck bar includes this search.");
        ImGui::SameLine();
        ImGui::Checkbox("Pulse candles", &a.searchPulse);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Also read signals on pulse candles: each closes once the price has moved as much as\n"
                              "4 average candles, like the chart's Pulse type. The size stays fixed while the pair\n"
                              "is traded. Orders always fill at real prices. The luck bar includes this search.");
        // The signal charts' own calls, tried as strategies on every timeframe and bar type.
        ImGui::TextUnformatted("Charts:");
        ImGui::SameLine();
        ImGui::Checkbox("Compass calls", &a.searchCompass);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Also try the Compass chart's calls as a strategy: LONG while the trend over 4 to 30 days\n"
                              "is clearly up, out when it fades; SHORT only where SHORT calls have paid on that pair.\n"
                              "It needs long history: on short timeframes the scan's bars may hold only a few calls.");
        ImGui::SameLine();
        ImGui::Checkbox("Tide turns", &a.searchTide);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Also try the Tide chart's turns as strategies: followed, faded, and only the strong\n"
                              "ones (each held 10 bars).");
        ImGui::SameLine();
        ImGui::Checkbox("Proof signals", &a.searchProof);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Also try the Proof chart's strong signals as strategies (stop 1.5 ATR, target 2R).");
        ImGui::SameLine();
        ImGui::Checkbox("Odds calls", &a.searchOdds);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Also try the Odds chart's calls as a strategy: in at each call with its target (0.3 typical\n"
                              "day moves) and stop (1.5 day moves). Most come true, but a broken one costs about five\n"
                              "kept ones: it pays only where they come true more often than that.");
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Every chart is in the search: candles and the bar charts above, and the signal charts\n"
                              "here. Line, area and the other candle styles draw the same candles. The luck bar\n"
                              "includes everything searched, so searching more does not let more luck through.");
        if (!a.allTimeframes) {
            ImGui::SameLine(0, 24);
            ImGui::SetNextItemWidth(w);
            if (ImGui::BeginCombo("Timeframe", kTimeframes[static_cast<size_t>(a.tfIndex)].label)) {
                for (int i = 3; i <= 10; ++i)
                    if (ImGui::Selectable(kTimeframes[static_cast<size_t>(i)].label, i == a.tfIndex)) a.tfIndex = i;
                ImGui::EndCombo();
            }
        }
        ImGui::SetNextItemWidth(w);
        ImGui::SetNextItemWidth(w);
        ImGui::SliderInt("Pairs to trade", &a.pairs, 1, 10);
        ImGui::SameLine(0, 24);
        ImGui::SetNextItemWidth(w);
        ImGui::SliderInt("Pairs to scan", &a.universe, 3, 80);
        ImGui::SetNextItemWidth(w);
        ImGui::InputDouble("Min 24h turnover (M USDT)", &a.minTurnoverMillions, 10, 50, "%.0f");
        ImGui::SameLine(0, 24);
        ImGui::Checkbox("Lower it if needed", &a.fillUniverse);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("When fewer pairs trade this much than \"Pairs to scan\", the minimum is lowered\n"
                              "(down to 5M USDT a day) until the count is reached.");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##symbols", "Or your own list, e.g. BTCUSDT, ETHUSDT, SOLUSDT (empty = scan the market)", &a.symbols);
        ImGui::Checkbox("Crypto only (skip gold, stocks)", &a.cryptoOnly);
        ImGui::SameLine(0, 24);
        ImGui::SetNextItemWidth(w);
        if (ImGui::BeginCombo("History", (std::to_string(a.bars) + " bars").c_str())) {
            for (int b : {2000, 4000, 6000, 10000, 20000})
                if (ImGui::Selectable((std::to_string(b) + " bars").c_str(), b == a.bars)) a.bars = b;
            ImGui::EndCombo();
        }
        std::string aiReview = "Use " + aiName(cfg_) + " in the scan";
        ImGui::Checkbox(aiReview.c_str(), &a.aiInScan);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The AI designs strategies tailored to the most promising pairs (from their\n"
                              "development data only; it never sees the final test) and reviews the\n"
                              "validated pairs with the news before they are traded.");
        if (a.aiInScan) {
            ImGui::SameLine(0, 24);
            ImGui::SetNextItemWidth(w);
            ImGui::SliderInt("Pairs it designs strategies for", &a.tailorPairs, 0, 20);
        }
        ImGui::Checkbox("Use news (CoinDesk, Cointelegraph, Decrypt, Bybit announcements)", &a.useNews);
        ImGui::SetNextItemWidth(w);
        float rescan = static_cast<float>(a.rescanHours);
        if (ImGui::SliderFloat("Rescan every (h)", &rescan, 1, 168, "%.0f")) a.rescanHours = rescan;

        ImGui::SeparatorText("Money and risk (from your account balance)");
        ImGui::SetNextItemWidth(260);
        ImGui::Combo("Position sizing", &a.sizing, kSizing, 3);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Kelly sizing risks more on pairs whose backtest had a bigger edge.\n"
                              "Full Kelly grows fastest on paper but has deep drawdowns; real results\n"
                              "are worse than backtests, so a fraction is safer. Always capped below.");
        ImGui::SetNextItemWidth(w);
        ImGui::InputDouble("Max risk per trade (% of equity)", &lim.maxRiskPerTradePct, 0.1, 0.5, "%.2f");
        ImGui::SetNextItemWidth(w);
        ImGui::InputDouble("Max open risk, all pairs (%)", &a.maxTotalRiskPct, 0.5, 1, "%.2f");
        ImGui::SameLine(0, 24);
        ImGui::SetNextItemWidth(w);
        ImGui::InputDouble("Max open risk, one side (%)", &a.maxSameSideRiskPct, 0.5, 1, "%.2f");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Most coins move with Bitcoin, so three longs are close to one big bet.\n"
                              "This caps the risk of all longs together (and of all shorts).");
        ImGui::SetNextItemWidth(w);
        ImGui::SliderInt("Max leverage", &lim.maxLeverage, 1, 25, "%dx");
        ImGui::SetNextItemWidth(w);
        ImGui::InputDouble("Max position (% of equity)", &a.maxPositionPctEquity, 10, 50, "%.0f");
        ImGui::SetNextItemWidth(w);
        ImGui::InputDouble("Daily loss limit (%)", &lim.maxDailyLossPct, 0.5, 1, "%.2f");
        ImGui::SetNextItemWidth(w);
        float dd[3] = {static_cast<float>(a.ddHalfPct), static_cast<float>(a.ddQuarterPct), static_cast<float>(a.ddStopPct)};
        if (ImGui::InputFloat3("Drawdown: half risk / quarter risk / stop (%)", dd, "%.0f")) {
            a.ddHalfPct = std::clamp<double>(dd[0], 0.5, 90);
            a.ddQuarterPct = std::clamp<double>(dd[1], a.ddHalfPct, 95);
            a.ddStopPct = std::clamp<double>(dd[2], a.ddQuarterPct, 99);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Measured from the highest equity the Auto Trader has seen. At the last level it\n"
                              "opens no new trades until you reset the high-water mark.");
        ImGui::Checkbox("Watchdog: pause a pair whose live results break from its backtest", &a.watchdog);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("A pair is paused after clearly more losses in a row, or a deeper drawdown (in R),\n"
                              "than its backtest ever had, or when it loses on average over 15+ live trades.");
        lim.maxRiskPerTradePct = std::clamp(lim.maxRiskPerTradePct, 0.05, 10.0);
        a.maxSameSideRiskPct = std::clamp(a.maxSameSideRiskPct, 0.1, 50.0);
        a.maxTotalRiskPct = std::clamp(a.maxTotalRiskPct, 0.1, 50.0);
        a.maxPositionPctEquity = std::clamp(a.maxPositionPctEquity, 1.0, 5000.0);
        lim.maxDailyLossPct = std::clamp(lim.maxDailyLossPct, 0.1, 100.0);
        ImGui::TextDisabled("These limits are shared with the AI autopilot. Leverage is only used as far as a position needs it.");
        ImGui::EndDisabled();
    }

    // ---- Actions ----
    if (!running) {
        if (scanner_.busy()) {
            ImGui::ProgressBar(scanner_.progress(), ImVec2(-90, 0), scanner_.status().c_str());
            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(-1, 0))) scanner_.cancel();
        } else {
            float bw = (ImGui::GetContentRegionAvail().x - 8) / 2;
            if (ImGui::Button("Scan now (suggest pairs)", ImVec2(bw, ImGui::GetFrameHeight() * 1.3f)))
                scanner_.start(bybit::endpointsFor(cfg_.env).marketRest, scanSettingsFromConfig(), aiRequest(cfg_), aiName(cfg_));
            ImGui::SameLine();
            std::string label = std::string("Start auto trading on ") + envLabel(cfg_.env);
            ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(cfg_.env == TradeEnv::Live ? IM_COL32(150, 50, 50, 255)
                                                                                         : IM_COL32(40, 120, 90, 255)));
            if (ImGui::Button(label.c_str(), ImVec2(-1, ImGui::GetFrameHeight() * 1.3f))) {
                if (cfg_.env == TradeEnv::Live) {
                    armAutoOpen_ = true;
                } else {
                    startAutoTrader();
                }
            }
            ImGui::PopStyleColor();
        }
    }

    // ---- Pairs being traded ----
    if (!st.slots.empty()) {
        ImGui::SeparatorText("Pairs being traded");
        if (ImGui::BeginTable("##slots", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
            for (const char* h : {"Pair", "Strategy", "Risk", "Position", "Live record", "State"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            for (const auto& s : st.slots) {
                ImGui::PushID(s.symbol.c_str());
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%s %s%s%s", s.symbol.c_str(), kTimeframes[static_cast<size_t>(s.tfIndex)].label,
                            s.source.plain() ? "" : (" " + s.source.shortLabel()).c_str(),
                            s.pinned ? " (yours)" : s.retiring ? " (leaving)" : "");
                if (s.paused) {
                    ImGui::TextColored(theme::v4(theme::kDown), "PAUSED");
                    if (running && ImGui::SmallButton("Resume")) auto_->resumePair(s.symbol);
                }
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", s.spec.name.c_str());
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::PushTextWrapPos(560);
                    ImGui::TextUnformatted(bt::describe(s.spec).c_str());
                    ImGui::Separator();
                    ImGui::Text("Development: %d trades, %+.1f%%, t=%.2f   Holdout: %d trades, %+.1f%%", s.train.trades,
                                s.train.netPct, s.train.tStat, s.test.trades, s.test.netPct);
                    if (!s.verdict.empty()) ImGui::TextWrapped("%s", s.verdict.c_str());
                    ImGui::TextDisabled("Watchdog limits: %d losses in a row, %.1fR drawdown (backtest worst: %d, %.1fR)",
                                        autotrade::streakLimit(s.expect), autotrade::drawdownLimitR(s.expect),
                                        s.expect.maxLossStreak, s.expect.maxDrawdownR);
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
                ImGui::TableNextColumn();
                ImGui::Text("%s%%", fmt(s.riskPct, 2).c_str());
                ImGui::TableNextColumn();
                std::string pos = "-";
                for (const auto& p : broker_->positionsFor(s.symbol))
                    pos = std::string(p.size > 0 ? "long " : "short ") + (p.upnl >= 0 ? "+" : "") + fmt(p.upnl, 2);
                ImGui::TextUnformatted(pos.c_str());
                ImGui::TableNextColumn();
                if (s.live.trades == 0) {
                    ImGui::TextDisabled("no closed trades");
                } else {
                    ImGui::TextColored(theme::v4(s.live.sumR >= 0 ? theme::kUp : theme::kDown), "%d trades %+.2fR", s.live.trades,
                                       s.live.sumR);
                    ImGui::TextDisabled("%.2fR/trade (backtest %.2fR)", s.live.meanR(), s.expect.avgR);
                }
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", s.state.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    // ---- Scan results ----
    const bt::ScanResult* scan = st.scan ? &*st.scan : scanResult_ ? &*scanResult_ : nullptr;
    if (scan) {
        ImGui::SeparatorText("Scan results");
        if (!scan->error.empty()) ImGui::TextColored(theme::v4(theme::kDown), "%s", scan->error.c_str());
        ImGui::TextDisabled("%s, %zu pairs, finished %s. Click a pair to open its chart.", scan->timeframe.c_str(),
                            scan->pairs.size(), scan->finishedAt > 0 ? fmtTime(scan->finishedAt, true).c_str() : "-");
        if (!scan->warnings.empty() && ImGui::CollapsingHeader(("Notes (" + std::to_string(scan->warnings.size()) + ")").c_str()))
            for (const auto& w : scan->warnings) ImGui::BulletText("%s", w.c_str());
        if (!scan->aiNotes.empty() && ImGui::CollapsingHeader((aiName(cfg_) + "'s review").c_str()))
            ImGui::TextWrapped("%s", scan->aiNotes.c_str());
        ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp |
                             ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable;
        float h = std::max(160.0f, ImGui::GetContentRegionAvail().y * (running ? 0.5f : 0.95f));
        if (ImGui::BeginTable("##scan", 11, tf, ImVec2(0, h))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            for (const char* c : {"Pick", "Pair", "TF / bars", "Best strategy (development)", "Trades", "Dev", "Edge t / luck", "Holdout",
                                  "Valid", "Risk", "Checks / AI / news"})
                ImGui::TableSetupColumn(c);
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < scan->pairs.size(); ++i) {
                const auto& p = scan->pairs[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (p.picked) ImGui::TextColored(theme::v4(theme::kUp), "yes");
                ImGui::TableNextColumn();
                if (ImGui::Selectable(p.symbol.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) {
                    if (!autopilot_.enabled() && !runner_.running()) {
                        int tf2 = p.tfIndex;
                        changeSeries(Category::Linear, p.symbol, tf2);
                    }
                }
                ImGui::TableNextColumn();
                ImGui::Text("%s%s", kTimeframes[static_cast<size_t>(p.tfIndex)].label,
                            p.source.plain() ? "" : (" " + p.source.shortLabel()).c_str());
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s%s", p.best.round > 0 ? "[AI] " : "", p.best.spec.name.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%d", p.best.result.train.trades);
                ImGui::TableNextColumn();
                ImGui::TextColored(theme::v4(p.best.result.train.netPct >= 0 ? theme::kUp : theme::kDown), "%+.1f%%",
                                   p.best.result.train.netPct);
                ImGui::TableNextColumn();
                ImGui::TextColored(theme::v4(p.best.result.beatsLuck ? theme::kUp : theme::kTextDim), "%.2f / %.2f",
                                   p.best.result.train.tStat, p.best.result.luckThreshold);
                ImGui::TableNextColumn();
                ImGui::TextColored(theme::v4(p.best.result.test.netPct >= 0 ? theme::kUp : theme::kDown), "%+.1f%%",
                                   p.best.result.test.netPct);
                ImGui::TableNextColumn();
                if (p.best.result.validated) ImGui::TextColored(theme::v4(theme::kUp), "yes");
                else ImGui::TextDisabled("no");
                ImGui::TableNextColumn();
                ImGui::Text("%s%%", fmt(p.riskPct, 2).c_str());
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", p.best.result.verdict.c_str());
                if (!p.skipReason.empty()) ImGui::TextColored(theme::v4(IM_COL32(230, 170, 60, 255)), "not picked: %s", p.skipReason.c_str());
                std::string ai = p.aiReason.empty() ? "" : aiName(cfg_) + (p.aiKeep ? " - trade: " : " - skip: ") + p.aiReason;
                if (!ai.empty() || !p.news.empty())
                    ImGui::TextWrapped("%s%s", ai.c_str(), p.news.empty() ? "" : ("  (" + std::to_string(p.news.size()) + " news)").c_str());
                if (!p.news.empty() && ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::PushTextWrapPos(520);
                    for (const auto& n : p.news) ImGui::BulletText("%s (%s)", n.title.c_str(), n.source.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    // ---- Log ----
    if (!st.log.empty()) {
        ImGui::SeparatorText("Activity");
        ImGui::BeginChild("##autolog", ImVec2(0, 0), ImGuiChildFlags_Borders);
        for (const auto& l : st.log) ImGui::TextWrapped("%s", l.c_str());
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20) ImGui::SetScrollHereY(1.0f);
        ImGui::EndChild();
    }
    ImGui::End();
}

}  // namespace cw
