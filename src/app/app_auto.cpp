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

bt::ScanSettings App::scanSettingsFromConfig() const { return scanSettingsFrom(cfg_, broker_ ? broker_->account().equity : 0); }

void App::startAutoTrader() {
    stopAuto("");
    autopilot_.disable("the Auto Trader took over");
    runner_.stop("the Auto Trader took over");
    AutoTrader::migrateWatchSlots(cfg_.env);
    if (!odds_ || !odds_->running()) claims_->set(TraderRole::Odds, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Odds));
    if (!gainers_ || !gainers_->running())
        claims_->set(TraderRole::Gainers, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Gainers));
    auto_ = std::make_unique<AutoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_, TraderRole::Auto, claims_);
    auto_->start();
    logInfo(std::string("Auto Trader started on ") + envLabel(cfg_.env));
}

void App::startOddsWatch() {
    auto& w = cfg_.autoTrade.watch;
    w.on = true;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    if (odds_ && odds_->running()) {
        odds_->setWatch(w);
        return;
    }
    stopOdds("");
    AutoTrader::migrateWatchSlots(cfg_.env);
    if (!auto_ || !auto_->running()) claims_->set(TraderRole::Auto, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Auto));
    if (!gainers_ || !gainers_->running())
        claims_->set(TraderRole::Gainers, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Gainers));
    odds_ = std::make_unique<AutoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_, TraderRole::Odds, claims_);
    odds_->start();
    logInfo(std::string("Odds trader started on ") + envLabel(cfg_.env));
}

void App::startGainersWatch() {
    auto& g = cfg_.autoTrade.gainers;
    g.on = true;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    if (gainers_ && gainers_->running()) {
        gainers_->setWatch(g);
        return;
    }
    stopGainers("");
    if (!auto_ || !auto_->running()) claims_->set(TraderRole::Auto, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Auto));
    if (!odds_ || !odds_->running()) claims_->set(TraderRole::Odds, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Odds));
    gainers_ = std::make_unique<AutoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_, TraderRole::Gainers, claims_);
    gainers_->start();
    logInfo(std::string("Gainers trader started on ") + envLabel(cfg_.env));
}

void App::startEcho() {
    auto& e = cfg_.echo;
    e.on = true;
    saveConfig(cfg_);
    savedConfig_ = serializeConfig(cfg_);
    if (echo_ && echo_->running()) {
        echo_->setSettings(e);
        return;
    }
    stopEcho("");
    if (!auto_ || !auto_->running()) claims_->set(TraderRole::Auto, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Auto));
    if (!odds_ || !odds_->running()) claims_->set(TraderRole::Odds, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Odds));
    if (!gainers_ || !gainers_->running()) claims_->set(TraderRole::Gainers, AutoTrader::savedOpenSymbols(cfg_.env, TraderRole::Gainers));
    echo_ = std::make_unique<EchoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_, claims_);
    echo_->start();
    echoLast_.reset();
    logInfo(std::string("Echo trader started on ") + envLabel(cfg_.env));
}

void App::stopEcho(const std::string& reason) {
    if (!echo_) return;
    if (echo_->running() && !reason.empty()) logInfo("Echo trader stopped: " + reason);
    echoLast_ = echo_->status();
    echo_->stop();
    echo_.reset();
}

void App::stopGainers(const std::string& reason) {
    if (!gainers_) return;
    if (gainers_->running() && !reason.empty()) logInfo("Gainers trader stopped: " + reason);
    gainersLast_ = gainers_->status();
    gainers_->stop();
    gainers_.reset();
}

void App::stopOdds(const std::string& reason) {
    if (!odds_) return;
    if (odds_->running() && !reason.empty()) logInfo("Odds trader stopped: " + reason);
    oddsLast_ = odds_->status();
    odds_->stop();
    odds_.reset();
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
    } else if (a.rules == bt::ScanRules::EveryCoin) {
        ImGui::TextWrapped(
            "Trades one rule on each of the %d most traded coins (or your list) on %s: the Gann HiLo turn with the Ichimoku "
            "cloud, on 4h candles, with the same risk on every trade. It looks the coins up again every %s h.",
            a.universe, envLabel(cfg_.env), fmt(a.rescanHours, 0).c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kTextDim));
        ImGui::TextWrapped(
            "Nothing is picked: in the tests the pairs a scan chose made next to nothing afterwards, all the big coins "
            "together did. The caps on open risk decide how many trades are open at once (about 4).");
        if (std::filesystem::exists(AutoTrader::statePath(cfg_.env)))
            ImGui::TextWrapped("Saved state from the last run found: starting continues with its pairs, open trades and records.");
        ImGui::PopStyleColor();
    } else {
        ImGui::TextWrapped(
            "Scans the most liquid USDT perpetuals (or your list), backtests %s on each, lets %s review the results with "
            "the latest news, picks the best pairs and trades them on %s. It rescans every %s h and rotates pairs.",
            a.rules == bt::ScanRules::Trend ? "the 55 trend rules" : "every built-in strategy", aiName(cfg_).c_str(), envLabel(cfg_.env),
            fmt(a.rescanHours, 0).c_str());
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

    // ---- Risk setup (one choice sets every risk setting) ----
    drawRiskSetup();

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
        int what = static_cast<int>(a.rules);
        const char* whats[] = {"One rule on every big coin (4h)", "Pairs a scan picks: trend rules (4h and 1D)",
                               "Pairs a scan picks: every strategy (30m to 12h)"};
        ImGui::SetNextItemWidth(-1);
        if (ImGui::Combo("##what", &what, whats, 3)) a.rules = static_cast<bt::ScanRules>(what);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kTextDim));
        ImGui::TextWrapped("%s", bt::scanRulesNote(a.rules));
        ImGui::PopStyleColor();
        const bool every = a.rules == bt::ScanRules::EveryCoin, everything = a.rules == bt::ScanRules::All;

        if (!every) {
            ImGui::Checkbox(everything ? "Search every timeframe (30m to 12h)" : "Search both (4h and 1D)", &a.allTimeframes);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(everything ? "Each pair is tested on 30m, 1h, 2h, 4h, 6h and 12h and trades on the timeframe\n"
                                               "where its best strategy is. The luck bar is measured with the same wide search,\n"
                                               "so looking harder does not let more luck through."
                                             : "Each pair is tested on 4h and daily bars and trades on the one where its best\n"
                                               "trend rule is.");
            if (!a.allTimeframes) {
                ImGui::SameLine(0, 24);
                ImGui::SetNextItemWidth(w);
                if (ImGui::BeginCombo("Timeframe", kTimeframes[static_cast<size_t>(a.tfIndex)].label)) {
                    for (int i = 3; i <= 10; ++i)
                        if (ImGui::Selectable(kTimeframes[static_cast<size_t>(i)].label, i == a.tfIndex)) a.tfIndex = i;
                    ImGui::EndCombo();
                }
            }
        }
        if (everything) {  // the trend rules are searched on candles only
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
            ImGui::SetTooltip("Also try the Odds chart's calls as a strategy: in at each call with its target (0.6 typical\n"
                              "day moves on 1h bars and longer, 0.3 on shorter ones) and stop (0.75 day moves), resting 48 h\n"
                              "after a loss. On 1h about 3 in 5 come true and a broken one costs about 1.4 kept ones: it\n"
                              "pays only where more come true than that.");
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Every chart is in the search: candles and the bar charts above, and the signal charts\n"
                              "here. Line, area and the other candle styles draw the same candles. The luck bar\n"
                              "includes everything searched, so searching more does not let more luck through.");
        }
        ImGui::SetNextItemWidth(w);
        if (every) {
            ImGui::SliderInt("Coins to trade", &a.universe, 5, 50);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("The most traded coins of the last 30 days. 10 to 25 did about as well as 20 in the tests;\n"
                                  "with 30 or more the gains of 2024-26 shrank. Coins whose smallest order is too big for\n"
                                  "your balance are left out and the next ones take their places.");
        } else {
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
        }
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##symbols",
                                 every ? "Or your own list, e.g. BTCUSDT, ETHUSDT, SOLUSDT (empty = the most traded coins)"
                                       : "Or your own list, e.g. BTCUSDT, ETHUSDT, SOLUSDT (empty = scan the market)",
                                 &a.symbols);
        ImGui::Checkbox("Crypto only (skip gold, stocks)", &a.cryptoOnly);
        if (!every) {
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
            if (a.aiInScan && everything) {  // with the trend rules the AI reviews but designs nothing
                ImGui::SameLine(0, 24);
                ImGui::SetNextItemWidth(w);
                ImGui::SliderInt("Pairs it designs strategies for", &a.tailorPairs, 0, 20);
            }
            ImGui::Checkbox("Use news (CoinDesk, Cointelegraph, Decrypt, Bybit announcements)", &a.useNews);
        }
        ImGui::SetNextItemWidth(w);
        float rescan = static_cast<float>(a.rescanHours);
        if (ImGui::SliderFloat(every ? "Look the coins up every (h)" : "Rescan every (h)", &rescan, 1, 168, "%.0f")) a.rescanHours = rescan;

        ImGui::SeparatorText("Money and risk (from your account balance)");
        const bool riskSet = cfg_.riskSetup.on;
        if (riskSet)
            wrappedColored(theme::kWarn, std::string("Set by the risk setup (") + riskModeName(cfg_.riskSetup.mode) +
                                             "). Turn it off above to change these yourself.");
        ImGui::BeginDisabled(riskSet);
        if (!every) {
            ImGui::SetNextItemWidth(260);
            ImGui::Combo("Position sizing", &a.sizing, kSizing, 3);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Kelly sizing risks more on pairs whose backtest had a bigger edge.\n"
                                  "Full Kelly grows fastest on paper but has deep drawdowns; real results\n"
                                  "are worse than backtests, so a fraction is safer. Always capped below.");
        }
        ImGui::SetNextItemWidth(w);
        ImGui::InputDouble(every ? "Risk per trade (% of equity)" : "Max risk per trade (% of equity)", &lim.maxRiskPerTradePct, 0.1, 0.5, "%.2f");
        ImGui::SetNextItemWidth(w);
        ImGui::InputDouble("Max open risk, all pairs (%)", &a.maxTotalRiskPct, 0.5, 1, "%.2f");
        ImGui::SameLine(0, 24);
        ImGui::SetNextItemWidth(w);
        ImGui::InputDouble("Max open risk, one side (%)", &a.maxSameSideRiskPct, 0.5, 1, "%.2f");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Most coins move with Bitcoin, so three longs are close to one big bet.\n"
                              "This caps the risk of all longs together (and of all shorts).");
        ImGui::SetNextItemWidth(w);
        ImGui::SliderInt("Max leverage", &lim.maxLeverage, 1, 100, "%dx");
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
        ImGui::Checkbox("Caps on: open risk caps and the daily loss limit", &a.capsOn);
        if (!a.capsOn) wrappedColored(IM_COL32(230, 90, 80, 255), "Caps OFF: no limit on open risk across pairs and no daily loss limit.");
        if (lim.maxRiskPerTradePct > 5)
            wrappedColored(IM_COL32(230, 90, 80, 255), "Risking " + fmt(lim.maxRiskPerTradePct, 0) +
                                                           "% of equity per trade: a few losses in a row can wipe out most of the account.");
        lim.maxRiskPerTradePct = std::clamp(lim.maxRiskPerTradePct, 0.05, 100.0);
        a.maxSameSideRiskPct = std::clamp(a.maxSameSideRiskPct, 0.1, 100.0);
        a.maxTotalRiskPct = std::clamp(a.maxTotalRiskPct, 0.1, 100.0);
        a.maxPositionPctEquity = std::clamp(a.maxPositionPctEquity, 1.0, 5000.0);
        lim.maxDailyLossPct = std::clamp(lim.maxDailyLossPct, 0.1, 100.0);
        ImGui::TextDisabled("These limits are shared with the AI autopilot. Leverage is only used as far as a position needs it.");
        ImGui::EndDisabled();  // set by the risk setup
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
            if (ImGui::Button(a.rules == bt::ScanRules::EveryCoin ? "Show the coins" : "Scan now (suggest pairs)", ImVec2(bw, ImGui::GetFrameHeight() * 1.3f)))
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

    // ---- The Odds trader (a trader of its own) ----
    drawOddsWatch();
    // ---- The Gainers trader (a trader of its own) ----
    drawGainersWatch();
    // ---- The Echo trader (a trader of its own) ----
    drawEchoTrader();

    // ---- Pairs being traded ----
    if (std::any_of(st.slots.begin(), st.slots.end(), [](const AutoSlot& s) { return !s.watch; })) {
        ImGui::SeparatorText(a.rules == bt::ScanRules::EveryCoin ? "Coins being traded" : "Pairs being traded");
        if (ImGui::BeginTable("##slots", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
            for (const char* h : {"Pair", "Strategy", "Risk", "Position", "Live record", "State"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            for (const auto& s : st.slots) {
                if (s.watch) continue;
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
                    if (!s.every)
                        ImGui::Text("Development: %d trades, %+.1f%%, t=%.2f   Holdout: %d trades, %+.1f%%", s.train.trades,
                                    s.train.netPct, s.train.tStat, s.test.trades, s.test.netPct);
                    if (!s.verdict.empty()) ImGui::TextWrapped("%s", s.verdict.c_str());
                    if (!s.every)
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
        ImGui::SeparatorText(scan->everyCoin ? "Coins it trades" : "Scan results");
        if (!scan->error.empty()) ImGui::TextColored(theme::v4(theme::kDown), "%s", scan->error.c_str());
        if (scan->everyCoin)
            ImGui::TextDisabled("%zu coins, the most traded of the last 30 days first, looked up %s. Click one to open its chart.",
                                scan->picks.size(), scan->finishedAt > 0 ? fmtTime(scan->finishedAt, true).c_str() : "-");
        else
            ImGui::TextDisabled("%s, %zu pairs, finished %s. Click a pair to open its chart.", scan->timeframe.c_str(),
                                scan->pairs.size(), scan->finishedAt > 0 ? fmtTime(scan->finishedAt, true).c_str() : "-");
        if (!scan->warnings.empty() && ImGui::CollapsingHeader(("Notes (" + std::to_string(scan->warnings.size()) + ")").c_str()))
            for (const auto& w : scan->warnings) ImGui::BulletText("%s", w.c_str());
        if (!scan->aiNotes.empty() && ImGui::CollapsingHeader((aiName(cfg_) + "'s review").c_str()))
            ImGui::TextWrapped("%s", scan->aiNotes.c_str());
        ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp |
                             ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable;
        float h = std::max(160.0f, ImGui::GetContentRegionAvail().y * (running ? 0.5f : 0.95f));
        auto openChart = [&](const bt::PairResult& p) {
            if (autopilot_.enabled() || runner_.running()) return;
            changeSeries(Category::Linear, p.symbol, p.tfIndex);
        };
        if (scan->everyCoin && ImGui::BeginTable("##coins", 5, tf, ImVec2(0, h))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            for (const char* c : {"Coin", "Traded a day (30 days)", "Trades (250 days)", "R a trade", "Risk"}) ImGui::TableSetupColumn(c);
            ImGui::TableHeadersRow();
            for (const auto& p : scan->pairs) {
                const auto& all = p.best.result.all;
                ImGui::PushID(p.symbol.c_str());
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable(p.symbol.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) openChart(p);
                ImGui::TableNextColumn();
                ImGui::Text("%sM USDT", fmt(p.dayTurnover / 1e6, 0).c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%d", all.trades);
                ImGui::TableNextColumn();
                if (all.trades > 0) ImGui::TextColored(theme::v4(all.avgR >= 0 ? theme::kUp : theme::kDown), "%+.2fR", all.avgR);
                ImGui::TableNextColumn();
                if (p.picked) ImGui::Text("%s%%", fmt(p.riskPct, 2).c_str());
                else ImGui::TextWrapped("left out: %s", p.skipReason.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (!scan->everyCoin && ImGui::BeginTable("##scan", 11, tf, ImVec2(0, h))) {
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
                if (ImGui::Selectable(p.symbol.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap)) openChart(p);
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

void App::drawRiskSetup() {
    auto& R = cfg_.riskSetup;
    if (!ImGui::CollapsingHeader(R.on ? (std::string("Risk setup: ") + riskModeName(R.mode) + " (sets every risk setting)###risk").c_str()
                                      : "Risk setup: off (you set the risk yourself)###risk",
                                 ImGuiTreeNodeFlags_DefaultOpen))
        return;
    ImGui::PushID("risk");
    bool changed = false;
    if (ImGui::Checkbox("Let the risk setup decide every risk setting from the balance", &R.on)) {
        changed = true;
        if (R.on) riskTuner_.requestNow();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Risk per trade, sizing, pairs and trades at once, leverage, open risk caps, daily loss limit,\n"
                          "drawdown steps and the Odds trader's risk: all chosen for the balance, again when it moves\n"
                          "20%%, at least once a day, and when you change the mode or the account.");
    const RiskMode modes[] = {RiskMode::Conservative, RiskMode::Balanced, RiskMode::Aggressive, RiskMode::Gambler};
    for (RiskMode m : modes) {
        ImGui::SameLine();
        if (m == RiskMode::Conservative) ImGui::NewLine();
        const bool sel = R.mode == m;
        if (m == RiskMode::Gambler) ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(IM_COL32(240, 120, 100, 255)));
        if (ImGui::RadioButton(riskModeName(m), sel) && !sel) {
            R.mode = m;
            changed = true;
            if (R.on) riskTuner_.requestNow();
        }
        if (m == RiskMode::Gambler) ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", riskModeBlurb(m).c_str());
    }
    ImGui::TextDisabled("%s", riskModeBlurb(R.mode).c_str());
    ImGui::BeginDisabled(!cfg_.aiEnabled);
    if (ImGui::Checkbox(("Let " + aiName(cfg_) + " choose inside the mode (otherwise built-in rules)").c_str(), &R.useAi)) {
        changed = true;
        if (R.on) riskTuner_.requestNow();
    }
    ImGui::EndDisabled();
    if (!cfg_.aiEnabled) {
        ImGui::SameLine();
        ImGui::TextDisabled("(AI is off: the rules decide)");
    }
    if (R.mode == RiskMode::Gambler)
        wrappedColored(IM_COL32(230, 90, 80, 255), "Gambler risks 5-20% of the balance per trade with up to 100x leverage. A few losses in "
                                                   "a row can take most of the account. Use it only with money you can lose.");
    if (R.on) {
        ImGui::BeginDisabled(riskTuner_.busy());
        if (ImGui::Button("Set it now")) riskTuner_.requestNow();
        ImGui::EndDisabled();
        ImGui::SameLine();
        std::string status = riskTuner_.status();
        if (!status.empty()) ImGui::TextWrapped("%s", status.c_str());
        if (R.lastAt > 0) {
            ImGui::TextWrapped("Last set %s for %s USDT by %s: %s", fmtTime(R.lastAt).c_str(), fmt(R.lastEquity, 2).c_str(),
                               R.lastBy.c_str(), R.lastReason.c_str());
            if (!R.lastChanges.empty() && ImGui::TreeNode(("What changed (" + std::to_string(R.lastChanges.size()) + ")").c_str())) {
                for (const auto& c : R.lastChanges) ImGui::BulletText("%s", c.c_str());
                ImGui::TreePop();
            }
        }
    }
    if (changed) {
        saveConfig(cfg_);
        savedConfig_ = serializeConfig(cfg_);
        riskCheckAt_ = 0;
    }
    ImGui::PopID();
}

void App::drawOddsWatch() {
    auto& w = cfg_.autoTrade.watch;
    if (odds_ && !odds_->running() && odds_->finished()) {
        oddsLast_ = odds_->status();
        odds_.reset();
    }
    const bool running = odds_ && odds_->running();
    const AutoStatus st = odds_ ? odds_->status() : oddsLast_;
    if (!watchListLoaded_) {
        watchListEdit_ = w.list;
        watchUseList_ = !w.list.empty();
        watchListLoaded_ = true;
    }
    const ImU32 warn = IM_COL32(230, 170, 60, 255), bad = IM_COL32(230, 90, 80, 255);
    const bool watching = running && st.watch.on;
    if (!ImGui::CollapsingHeader("Odds trader: trades the Odds chart's calls on many markets (separate from the Auto Trader)",
                                 running || w.on ? ImGuiTreeNodeFlags_DefaultOpen : 0))
        return;
    ImGui::PushID("oddswatch");
    if (running) {
        int markets = 0;
        for (const auto& s : st.slots) markets += s.watch && !s.retiring;
        badge(watching ? "RUNNING" : "STOPPING", watching ? theme::kUp : theme::kWarn);
        ImGui::SameLine();
        ImGui::TextWrapped("%s", st.phase.c_str());
        if (st.account.valid)
            ImGui::TextDisabled("Equity %s USDT, open risk %s%%, %d trades today%s", fmt(st.account.equity, 2).c_str(),
                                fmt(st.openRiskPct, 2).c_str(), st.tradesToday, st.haltedToday ? " (daily loss limit reached)" : "");
        (void)markets;
    }
    if (!st.watchNote.empty()) wrappedColored(warn, st.watchNote);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kTextDim));
    ImGui::TextWrapped(
        "At every bar close it reads the Odds chart of each market. When one makes a call, the call becomes a trade: in at "
        "market, the call's own target as the take-profit and its own stop as the stop-loss, closed at market after 7 days if "
        "neither is touched. At most the number below are open at once; when more calls come together, the most likely go first. "
        "It can also join calls that are still open while most of their move is left. It runs on its own, beside the Auto "
        "Trader, and only manages the trades it opened.");
    ImGui::PopStyleColor();

    const float wid = 220;
    if (ImGui::RadioButton("The most traded USDT perpetuals", !watchUseList_)) watchUseList_ = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("These markets", watchUseList_)) watchUseList_ = true;
    if (!watchUseList_) {
        ImGui::SetNextItemWidth(wid);
        ImGui::SliderInt("Markets to watch", &w.count, 1, 50);
    } else {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##list", "BTCUSDT, ETHUSDT, SOLUSDT", &watchListEdit_);
    }
    w.list = watchUseList_ ? trim(watchListEdit_) : std::string();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Timeframe");
    for (int i = oddswatch::kMinTf; i <= oddswatch::kMaxTf; ++i) {
        ImGui::SameLine();
        if (ImGui::RadioButton(kTimeframes[static_cast<size_t>(i)].label, w.tfIndex == i)) w.tfIndex = i;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(measured on 15m and 1h; on 4h its calls barely paid)");
    if (cfg_.riskSetup.on)
        wrappedColored(theme::kWarn, std::string("Trades at once, risk, leverage and caps are set by the risk setup (") +
                                         riskModeName(cfg_.riskSetup.mode) + ").");
    ImGui::BeginDisabled(cfg_.riskSetup.on);
    ImGui::SetNextItemWidth(wid);
    ImGui::SliderInt("Trades at once", &w.maxTrades, 1, 20);
    ImGui::SameLine(0, 24);
    ImGui::SetNextItemWidth(wid);
    ImGui::InputDouble("Risk per trade (% of equity)", &w.riskPct, 0.25, 1, "%.2f");
    ImGui::SetNextItemWidth(wid);
    ImGui::SliderInt("Max leverage", &w.maxLeverage, 1, 100, "%dx");
    ImGui::EndDisabled();
    ImGui::SameLine(0, 24);
    ImGui::Checkbox("Join open calls (while 70% of their move is left)", &w.joinOpen);
    ImGui::BeginDisabled(cfg_.riskSetup.on);
    ImGui::Checkbox("Caps", &w.capsOn);
    if (w.capsOn) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110);
        ImGui::InputDouble("open risk, total (%)", &w.maxTotalRiskPct, 0.5, 1, "%.2f");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110);
        ImGui::InputDouble("one side (%)", &w.maxSideRiskPct, 0.5, 1, "%.2f");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110);
        ImGui::InputDouble("daily loss (%)", &w.dailyLossPct, 0.5, 1, "%.2f");
    } else {
        ImGui::SameLine();
        ImGui::TextColored(theme::v4(bad), "OFF: no limit on open risk, no daily loss limit");
    }
    ImGui::EndDisabled();
    // Loss control: how far a call's stop is, and how long a market rests after a loss.
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Stop");
    static constexpr struct { const char* label; double moves; } kStops[] = {
        {"Tight (0.75)", odds::kStopTight}, {"Medium (1.0)", odds::kStopMedium}, {"Wide (1.5)", odds::kStopWide}};
    for (const auto& k : kStops) {
        ImGui::SameLine();
        if (ImGui::RadioButton(k.label, std::abs(w.stopMoves - k.moves) < 1e-6)) w.stopMoves = k.moves;
    }
    ImGui::SameLine(0, 24);
    ImGui::TextUnformatted("Rest after a loss");
    static constexpr struct { const char* label; double hours; } kRests[] = {{"Off", 0}, {"24 h", 24}, {"48 h", 48}, {"72 h", 72}};
    for (const auto& k : kRests) {
        ImGui::SameLine();
        ImGui::PushID(k.label);
        if (ImGui::RadioButton(k.label, std::abs(w.pauseHours - k.hours) < 1e-6)) w.pauseHours = k.hours;
        ImGui::PopID();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Day moves: a typical day's move of the market. The target is 0.6 of one on 1h bars and\n"
                          "longer and 0.3 on shorter ones (0.3 everywhere before 0.13.0).\n"
                          "With the near target and the wide stop (1.5) a broken call cost about five kept ones, and in\n"
                          "2024-2026 the losses ate all the wins (8 coins, 1h: -0.01 R a call, worst run -80 R).\n"
                          "Tight (0.75) with a 48 h rest and the far target: about 3 in 5 come true and a loss costs\n"
                          "about 1.4 wins. Replayed as it runs on 8 coins, 1h: +0.039 R a call in 2020-2023 and +0.063 R\n"
                          "in 2024-2026 (the near target: +0.014 R and +0.016 R), worst run -45 R. The chances shown are\n"
                          "measured for the target and stop in use.\n"
                          "The rest: broken calls come in runs, so after one a market gets no new trade for a while.\n"
                          "A take-profit filled as a market order costs some of it (+0.055 R a call in 2024-2026).");
    const bool farTarget = odds::targetFor(kTimeframes[static_cast<size_t>(std::clamp(w.tfIndex, 0, 12))].seconds) == odds::kTargetFar;
    if (w.stopMoves > odds::kStopMedium + 1e-6)
        wrappedColored(warn, farTarget ? "Wide stop: one broken call costs about 2.6 kept ones. On 1h history it made less than Tight "
                                         "with a 48 h rest (+0.039 R a call against +0.063 R in 2024-2026)."
                                       : "Wide stop: one broken call costs about five kept ones. It lost money on 2024-2026 history; "
                                         "Tight with a 48 h rest held up better.");
    else if (w.pauseHours <= 0)
        wrappedColored(warn, "No rest after a loss: broken calls come in runs, and the rest kept the worst runs shorter.");
    w.stopMoves = std::clamp(w.stopMoves, odds::kStopTight, odds::kStopWide);
    w.pauseHours = std::clamp(w.pauseHours, 0.0, 168.0);
    w.count = std::clamp(w.count, 1, 50);
    w.maxTrades = std::clamp(w.maxTrades, 1, 20);
    w.riskPct = std::clamp(w.riskPct, 0.05, 100.0);
    w.maxLeverage = std::clamp(w.maxLeverage, 1, 100);
    w.maxTotalRiskPct = std::clamp(w.maxTotalRiskPct, 0.1, 100.0);
    w.maxSideRiskPct = std::clamp(w.maxSideRiskPct, 0.1, 100.0);
    w.dailyLossPct = std::clamp(w.dailyLossPct, 0.1, 100.0);
    if (!oddswatch::timeframeAllowed(w.tfIndex)) w.tfIndex = 5;
    if (w.riskPct > 5)
        wrappedColored(bad, "Risking " + fmt(w.riskPct, 0) + "% of equity per trade: one broken call costs that much, and a few "
                            "in a row can wipe out most of the account.");
    const double cap = std::min(w.maxSideRiskPct, w.maxTotalRiskPct);
    if (w.capsOn && w.maxTrades * w.riskPct > cap + 1e-9)
        wrappedColored(warn, "Open risk is capped at " + fmt(w.maxSideRiskPct, 2) + "% on one side and " + fmt(w.maxTotalRiskPct, 2) +
                                 "% in total: about " + std::to_string(static_cast<int>(std::floor(cap / w.riskPct + 1e-9))) +
                                 " trades of " + fmt(w.riskPct, 2) + "% fit, later calls are traded smaller or not at all (Odds calls are "
                                 "mostly SHORT, so they share one side). Turn the caps off to trade past them.");

    // ---- Actions
    if (oddsScan_.busy()) {
        ImGui::ProgressBar(oddsScan_.progress(), ImVec2(-90, 0), oddsScan_.status().c_str());
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(-1, 0))) oddsScan_.cancel();
    } else {
        if (ImGui::Button("Scan now (no trading)"))
            oddsScan_.start(bybit::endpointsFor(cfg_.env).marketRest, w.count, w.list, w.tfIndex,
                            oddswatch::exits(w.stopMoves, w.pauseHours));
        ImGui::SameLine();
        if (running) {
            OddsWatchSettings next = w;
            next.on = st.watch.on;
            if (!(next == st.watch)) {
                if (ImGui::Button("Apply to the running trader")) {
                    w.on = st.watch.on;
                    odds_->setWatch(next);
                }
                ImGui::SameLine();
            }
            if (watching) {
                if (ImGui::Button("Stop taking trades")) {
                    w.on = false;
                    odds_->setWatch(w);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open trades are managed until they close; then it stops.");
                ImGui::SameLine();
            } else {
                if (ImGui::Button("Take trades again")) startOddsWatch();
                ImGui::SameLine();
            }
            ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(IM_COL32(150, 50, 50, 255)));
            if (ImGui::Button("Stop now")) {
                w.on = false;
                stopOdds("stopped by you");
                AutoTrader::stopWatchSaved(cfg_.env);
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open trades keep their target and stop on the exchange.");
        } else {
            std::string label = std::string("Start the Odds trader on ") + envLabel(cfg_.env);
            ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(cfg_.env == TradeEnv::Live ? IM_COL32(150, 50, 50, 255)
                                                                                         : IM_COL32(40, 120, 90, 255)));
            if (ImGui::Button(label.c_str())) {
                if (w.list.empty() || !oddswatch::parseList(w.list).empty()) {
                    if (cfg_.env == TradeEnv::Live) armWatchOpen_ = true;
                    else startOddsWatch();
                }
            }
            ImGui::PopStyleColor();
        }
    }

    // ---- Its markets
    std::vector<const AutoSlot*> ws;
    for (const auto& s : st.slots)
        if (s.watch) ws.push_back(&s);
    // Open trades first, then open calls (the most likely first), then the rest; markets leaving last.
    auto callChance = [](const AutoSlot* s) { return s->odds && s->odds->call.open ? s->odds->call.chance : -1.0; };
    std::stable_sort(ws.begin(), ws.end(), [&](const AutoSlot* x, const AutoSlot* y) {
        if (x->open.active != y->open.active) return x->open.active;
        if (x->retiring != y->retiring) return !x->retiring;
        if (callChance(x) != callChance(y)) return callChance(x) > callChance(y);
        return x->symbol < y->symbol;
    });
    auto oddsNow = [&](const oddswatch::Reading& r) {
        if (!r.error.empty()) {
            ImGui::TextDisabled("%s", r.error.c_str());
        } else if (r.call.open) {
            ImGui::TextColored(theme::v4(r.call.side > 0 ? theme::kUp : theme::kDown), "%s", r.verdict.c_str());
        } else {
            ImGui::TextDisabled("NEUTRAL");
        }
        if (r.chanceLong >= 0 && r.chanceShort >= 0)
            ImGui::TextDisabled("L %.0f%%  S %.0f%%", std::floor(r.chanceLong * 100), std::floor(r.chanceShort * 100));
    };
    ImGuiTableFlags tflags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV;
    if (!ws.empty()) {
        ImGui::SeparatorText("Watched markets");
        if (ImGui::BeginTable("##watch", 5, tflags)) {
            for (const char* h : {"Market", "Odds now", "Trade", "Live record", "State"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            for (const AutoSlot* s : ws) {
                ImGui::PushID(s->symbol.c_str());
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable((s->symbol + " " + kTimeframes[static_cast<size_t>(s->tfIndex)].label + (s->retiring ? " (leaving)" : ""))
                                          .c_str(),
                                      false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap) &&
                    !autopilot_.enabled() && !runner_.running()) {
                    int tf2 = s->tfIndex;
                    changeSeries(Category::Linear, s->symbol, tf2);
                }
                ImGui::TableNextColumn();
                if (s->odds) oddsNow(*s->odds);
                else ImGui::TextDisabled("reading...");
                ImGui::TableNextColumn();
                std::string pos = "-";
                for (const auto& p : broker_->positionsFor(s->symbol))
                    pos = std::string(p.size > 0 ? "long " : "short ") + (p.upnl >= 0 ? "+" : "") + fmt(p.upnl, 2);
                ImGui::TextUnformatted(pos.c_str());
                ImGui::TableNextColumn();
                if (s->live.trades == 0) ImGui::TextDisabled("no closed trades");
                else ImGui::TextColored(theme::v4(s->live.sumR >= 0 ? theme::kUp : theme::kDown), "%d of %d won, %+.2fR", s->live.wins,
                                        s->live.trades, s->live.sumR);
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", s->state.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    // ---- The last scan
    if (auto r = oddsScan_.result()) {
        ImGui::SeparatorText(("Odds scan: " + std::string(kTimeframes[static_cast<size_t>(r->tfIndex)].label) + ", " +
                              fmtTime(r->finishedAt, true))
                                 .c_str());
        if (!r->error.empty()) ImGui::TextColored(theme::v4(theme::kDown), "%s", r->error.c_str());
        if (!r->note.empty()) wrappedColored(warn, r->note);
        int openCalls = 0;
        for (const auto& row : r->rows) openCalls += row.call.open;
        if (!r->rows.empty())
            ImGui::TextDisabled("%d of %zu markets have a call open now. Click one to open its chart.", openCalls, r->rows.size());
        float h = std::min(360.0f, ImGui::GetTextLineHeightWithSpacing() * 2.2f * static_cast<float>(r->rows.size() + 1));
        if (!r->rows.empty() && ImGui::BeginTable("##oddsscan", 4, tflags | ImGuiTableFlags_ScrollY, ImVec2(0, h))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            for (const char* c : {"Market", "Odds now", "Its call", "Its record"}) ImGui::TableSetupColumn(c);
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < r->rows.size(); ++i) {
                const auto& row = r->rows[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable(row.symbol.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap) &&
                    !autopilot_.enabled() && !runner_.running()) {
                    int tf2 = row.tfIndex;
                    changeSeries(Category::Linear, row.symbol, tf2);
                }
                ImGui::TableNextColumn();
                oddsNow(row);
                ImGui::TableNextColumn();
                const int pd = row.price > 0 ? std::clamp(static_cast<int>(std::ceil(-std::log10(row.price))) + 4, 2, 8) : 2;
                if (!row.error.empty()) ImGui::TextDisabled("-");
                else if (row.call.open)
                    ImGui::TextWrapped("target %s, stop %s, made %s", fmt(row.call.target, pd).c_str(), fmt(row.call.stop, pd).c_str(),
                                      fmtTime(row.call.madeAt, true).c_str());
                else if (row.call.side != 0)
                    ImGui::TextDisabled("last: %s %s", row.call.side > 0 ? "LONG" : "SHORT",
                                        row.call.result > 0 ? "came true" : row.call.result < 0 ? "broke" : "ran out of time");
                else ImGui::TextDisabled("no call yet");
                ImGui::TableNextColumn();
                if (row.record.calls > 0)
                    ImGui::Text("%d of %d came true, %+.2f%% a call", row.record.kept, row.record.calls, row.record.avgPct);
                else ImGui::TextDisabled("no calls shown yet");
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::PopID();
}

void App::drawGainersWatch() {
    auto& g = cfg_.autoTrade.gainers;
    if (gainers_ && !gainers_->running() && gainers_->finished()) {
        gainersLast_ = gainers_->status();
        gainers_.reset();
    }
    const bool running = gainers_ && gainers_->running();
    const AutoStatus st = gainers_ ? gainers_->status() : gainersLast_;
    if (!gainersListLoaded_) {
        gainersListEdit_ = g.list;
        gainersUseList_ = !g.list.empty();
        gainersListLoaded_ = true;
    }
    const ImU32 warn = IM_COL32(230, 170, 60, 255), bad = IM_COL32(230, 90, 80, 255);
    const bool watching = running && st.watch.on;
    if (!ImGui::CollapsingHeader("Gainers trader: buys coins whose Gainers radar shows a likely +10% day (separate)",
                                 running || g.on ? ImGuiTreeNodeFlags_DefaultOpen : 0))
        return;
    ImGui::PushID("gainerswatch");
    if (running) {
        badge(watching ? "RUNNING" : "STOPPING", watching ? theme::kUp : theme::kWarn);
        ImGui::SameLine();
        ImGui::TextWrapped("%s", st.phase.c_str());
        if (st.account.valid)
            ImGui::TextDisabled("Equity %s USDT, open risk %s%%, %d trades today%s", fmt(st.account.equity, 2).c_str(),
                                fmt(st.openRiskPct, 2).c_str(), st.tradesToday, st.haltedToday ? " (daily loss limit reached)" : "");
    }
    if (!st.watchNote.empty()) wrappedColored(warn, st.watchNote);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kTextDim));
    ImGui::TextWrapped(
        "Every hour it reads the Gainers radar of each market: the chance of a +10%% rise within 24 hours, from what came "
        "before past gainers (bigger and growing hourly swings, volume back near its 30-day normal, a younger and busier "
        "market). When the chance reaches the level below, it buys at market with a stop below, raises a trailing stop "
        "behind the best price, and closes after the hours set if neither is hit. A coin then waits before its next trade. "
        "It runs on its own, beside the Auto Trader and the Odds trader, and only manages the trades it opened.");
    ImGui::PopStyleColor();
    wrappedColored(warn,
                   "What the history showed (678 coins, delisted ones included, 0.2% costs): the same pattern comes before -10% "
                   "days about as often, so it finds big moves, not their direction. Buying with this stop and trailing stop made "
                   "+0.33% a trade in 2020-2023 and +0.18% in 2024-2026, with 39% of trades winning and the median trade losing "
                   "2.6%: a few big gainers paid for many small losses. 2022, 2023 and 2026 so far lost money.");

    const float wid = 220;
    if (ImGui::RadioButton("The most traded USDT perpetuals", !gainersUseList_)) gainersUseList_ = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("These markets", gainersUseList_)) gainersUseList_ = true;
    if (!gainersUseList_) {
        ImGui::SetNextItemWidth(wid);
        ImGui::SliderInt("Markets to watch", &g.count, 1, 100);
        ImGui::SameLine();
        ImGui::TextDisabled("(more markets, more setups: gainers are often outside the top 20)");
    } else {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##list", "SOLUSDT, DOGEUSDT, WIFUSDT", &gainersListEdit_);
    }
    g.list = gainersUseList_ ? trim(gainersListEdit_) : std::string();
    ImGui::TextDisabled("Timeframe: 1h (the radar reads 30 days of hourly bars)");

    float chancePct = static_cast<float>(g.minChance * 100);
    ImGui::SetNextItemWidth(wid);
    if (ImGui::SliderFloat("Buy at a +10% chance of", &chancePct, 5, 40, "%.0f%%")) g.minChance = std::round(chancePct) / 100.0;
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Any coin's chance of +10%% within 24 h was 4.6%% in the history.\n"
                          "When the radar said 10-20%%, 12.3%% of them rose 10%%; 20-30%%: 18.9%%; 30%% or more: 26.5%%\n"
                          "(measured on 2024-2026, which the radar never saw). 15%% was the line tested;\n"
                          "a higher line gives fewer trades, not clearly better ones.");
    ImGui::SetNextItemWidth(wid);
    ImGui::SliderInt("Trades at once", &g.maxTrades, 1, 20);
    ImGui::SameLine(0, 24);
    ImGui::SetNextItemWidth(wid);
    ImGui::InputDouble("Risk per trade (% of equity)", &g.riskPct, 0.25, 1, "%.2f");
    ImGui::SetNextItemWidth(wid);
    ImGui::SliderInt("Max leverage", &g.maxLeverage, 1, 100, "%dx");
    ImGui::Checkbox("Caps", &g.capsOn);
    if (g.capsOn) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110);
        ImGui::InputDouble("open risk, total (%)", &g.maxTotalRiskPct, 0.5, 1, "%.2f");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110);
        ImGui::InputDouble("one side (%)", &g.maxSideRiskPct, 0.5, 1, "%.2f");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110);
        ImGui::InputDouble("daily loss (%)", &g.dailyLossPct, 0.5, 1, "%.2f");
    } else {
        ImGui::SameLine();
        ImGui::TextColored(theme::v4(bad), "OFF: no limit on open risk, no daily loss limit");
    }
    // Exits: stop, trailing stop, time; and the wait before a coin's next trade.
    float stopF = static_cast<float>(g.stopMoves), trailF = static_cast<float>(g.trailMoves);
    ImGui::SetNextItemWidth(wid);
    if (ImGui::SliderFloat("Stop (day moves below the buy)", &stopF, 0.5f, 2.0f, "%.2f")) g.stopMoves = stopF;
    ImGui::SameLine(0, 24);
    ImGui::SetNextItemWidth(wid);
    if (ImGui::SliderFloat("Trailing stop (day moves below the best)", &trailF, 0.0f, 3.0f, trailF <= 0.001f ? "off" : "%.2f"))
        g.trailMoves = trailF;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Out after");
    static constexpr int kHolds[] = {12, 24, 48, 72};
    for (int h : kHolds) {
        ImGui::SameLine();
        ImGui::PushID(h);
        if (ImGui::RadioButton((std::to_string(h) + " h").c_str(), g.holdHours == h)) g.holdHours = h;
        ImGui::PopID();
    }
    ImGui::SameLine(0, 24);
    ImGui::TextUnformatted("A coin waits");
    static constexpr struct { const char* label; double hours; } kWaits[] = {{"24 h", 24}, {"48 h", 48}, {"72 h", 72}};
    for (const auto& k : kWaits) {
        ImGui::SameLine();
        ImGui::PushID(k.label);
        if (ImGui::RadioButton(k.label, std::abs(g.pauseHours - k.hours) < 1e-6)) g.pauseHours = k.hours;
        ImGui::PopID();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Day moves: a typical day's move of the coin (its last 24 hours).\n"
                          "Tested: stop 0.75, trailing stop 1.0, out after 24 h, a coin waits 48 h after a trade.\n"
                          "A wider stop or a longer hold did not help. Without the trailing stop the gains of the few\n"
                          "big gainers were given back more often. Following breakouts and fading them both lost.");
    if (std::abs(g.stopMoves - gainers::kStopMoves) > 1e-6 || std::abs(g.trailMoves - gainers::kTrailMoves) > 1e-6 ||
        g.holdHours != gainers::kHoldHours || std::abs(g.minChance - gainers::kDefaultMinChance) > 1e-6)
        wrappedColored(warn, "These are not the tested settings (buy at 15%, stop 0.75, trailing stop 1.0, out after 24 h): "
                             "the measured results above do not apply to them.");
    g.count = std::clamp(g.count, 1, 100);
    g.maxTrades = std::clamp(g.maxTrades, 1, 20);
    g.riskPct = std::clamp(g.riskPct, 0.05, 100.0);
    g.maxLeverage = std::clamp(g.maxLeverage, 1, 100);
    g.maxTotalRiskPct = std::clamp(g.maxTotalRiskPct, 0.1, 100.0);
    g.maxSideRiskPct = std::clamp(g.maxSideRiskPct, 0.1, 100.0);
    g.dailyLossPct = std::clamp(g.dailyLossPct, 0.1, 100.0);
    g.minChance = std::clamp(g.minChance, 0.05, 0.40);
    g.stopMoves = std::clamp(g.stopMoves, 0.5, 2.0);
    g.trailMoves = std::clamp(g.trailMoves, 0.0, 3.0);
    g.holdHours = std::clamp(g.holdHours, 1, 168);
    g.pauseHours = std::clamp(g.pauseHours, 0.0, 168.0);
    g.tfIndex = 5;
    g.joinOpen = false;
    if (g.riskPct > 5)
        wrappedColored(bad, "Risking " + fmt(g.riskPct, 0) + "% of equity per trade: most of these trades lose, often several "
                            "in a row, and a run of them can wipe out most of the account.");
    const double cap = std::min(g.maxSideRiskPct, g.maxTotalRiskPct);
    if (g.capsOn && g.maxTrades * g.riskPct > cap + 1e-9)
        wrappedColored(warn, "Open risk is capped at " + fmt(g.maxSideRiskPct, 2) + "% on one side and " + fmt(g.maxTotalRiskPct, 2) +
                                 "% in total: about " + std::to_string(static_cast<int>(std::floor(cap / g.riskPct + 1e-9))) +
                                 " trades of " + fmt(g.riskPct, 2) + "% fit (all its trades are LONG, so they share one side).");

    // ---- Actions
    if (gainersScan_.busy()) {
        ImGui::ProgressBar(gainersScan_.progress(), ImVec2(-90, 0), gainersScan_.status().c_str());
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(-1, 0))) gainersScan_.cancel();
    } else {
        if (ImGui::Button("Scan now (no trading)"))
            gainersScan_.startGainers(bybit::endpointsFor(cfg_.env).marketRest, g.count, g.list, g.minChance, g.stopMoves);
        ImGui::SameLine();
        if (running) {
            OddsWatchSettings next = g;
            next.on = st.watch.on;
            if (!(next == st.watch)) {
                if (ImGui::Button("Apply to the running trader")) {
                    g.on = st.watch.on;
                    gainers_->setWatch(next);
                }
                ImGui::SameLine();
            }
            if (watching) {
                if (ImGui::Button("Stop taking trades")) {
                    g.on = false;
                    gainers_->setWatch(g);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open trades are managed until they close; then it stops.");
                ImGui::SameLine();
            } else {
                if (ImGui::Button("Take trades again")) startGainersWatch();
                ImGui::SameLine();
            }
            ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(IM_COL32(150, 50, 50, 255)));
            if (ImGui::Button("Stop now")) {
                g.on = false;
                stopGainers("stopped by you");
                AutoTrader::stopWatchSaved(cfg_.env, TraderRole::Gainers);
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Open trades keep their stop on the exchange; the trailing stop and the time exit stop moving.");
        } else {
            std::string label = std::string("Start the Gainers trader on ") + envLabel(cfg_.env);
            ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(cfg_.env == TradeEnv::Live ? IM_COL32(150, 50, 50, 255)
                                                                                         : IM_COL32(40, 120, 90, 255)));
            if (ImGui::Button(label.c_str())) {
                if (g.list.empty() || !oddswatch::parseList(g.list).empty()) {
                    if (cfg_.env == TradeEnv::Live) armGainersOpen_ = true;
                    else startGainersWatch();
                }
            }
            ImGui::PopStyleColor();
        }
    }

    auto chanceCell = [&](const oddswatch::Reading& r) {
        if (!r.error.empty()) {
            ImGui::TextDisabled("%s", r.error.c_str());
            return;
        }
        const bool setup = r.chanceLong >= g.minChance - 1e-12;
        ImGui::TextColored(theme::v4(setup ? theme::kUp : theme::kTextDim), "+10%%: %s", gainers::chanceText(r.chanceLong).c_str());
        ImGui::SameLine();
        ImGui::TextDisabled(" -10%%: %s", gainers::chanceText(r.chanceShort).c_str());
    };
    auto patternCell = [&](const oddswatch::Reading& r) {
        if (!r.error.empty()) ImGui::TextDisabled("-");
        else if (r.reason.empty()) ImGui::TextDisabled("nothing unusual");
        else ImGui::TextWrapped("%s", r.reason.c_str());
    };
    ImGuiTableFlags tflags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV;

    // ---- Its markets: open trades first, then the likeliest gainers.
    std::vector<const AutoSlot*> ws;
    for (const auto& s : st.slots)
        if (s.watch) ws.push_back(&s);
    auto up = [](const AutoSlot* s) { return s->odds && s->odds->error.empty() ? s->odds->chanceLong : -1.0; };
    std::stable_sort(ws.begin(), ws.end(), [&](const AutoSlot* x, const AutoSlot* y) {
        if (x->open.active != y->open.active) return x->open.active;
        if (x->retiring != y->retiring) return !x->retiring;
        if (up(x) != up(y)) return up(x) > up(y);
        return x->symbol < y->symbol;
    });
    if (!ws.empty()) {
        ImGui::SeparatorText("Watched markets");
        if (ImGui::BeginTable("##gwatch", 5, tflags)) {
            for (const char* h : {"Market", "Chance in 24 h", "Trade", "Live record", "State"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            for (const AutoSlot* s : ws) {
                ImGui::PushID(s->symbol.c_str());
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable((s->symbol + " 1h" + (s->retiring ? " (leaving)" : "")).c_str(), false,
                                      ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap) &&
                    !autopilot_.enabled() && !runner_.running()) {
                    int tf2 = 5;
                    changeSeries(Category::Linear, s->symbol, tf2);
                }
                ImGui::TableNextColumn();
                if (s->odds) chanceCell(*s->odds);
                else ImGui::TextDisabled("reading...");
                ImGui::TableNextColumn();
                std::string pos = "-";
                for (const auto& p : broker_->positionsFor(s->symbol))
                    pos = std::string(p.size > 0 ? "long " : "short ") + (p.upnl >= 0 ? "+" : "") + fmt(p.upnl, 2);
                ImGui::TextUnformatted(pos.c_str());
                ImGui::TableNextColumn();
                if (s->live.trades == 0) ImGui::TextDisabled("no closed trades");
                else ImGui::TextColored(theme::v4(s->live.sumR >= 0 ? theme::kUp : theme::kDown), "%d of %d won, %+.2fR", s->live.wins,
                                        s->live.trades, s->live.sumR);
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", s->state.c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    // ---- The last scan
    if (auto r = gainersScan_.result()) {
        ImGui::SeparatorText(("Gainers scan: 1h, " + fmtTime(r->finishedAt, true)).c_str());
        if (!r->error.empty()) ImGui::TextColored(theme::v4(theme::kDown), "%s", r->error.c_str());
        if (!r->note.empty()) wrappedColored(warn, r->note);
        int setups = 0;
        for (const auto& row : r->rows) setups += row.error.empty() && row.chanceLong >= g.minChance - 1e-12;
        if (!r->rows.empty())
            ImGui::TextDisabled("%d of %zu markets are at the %s%% line now (any coin: 4.6%%). Click one to open its chart.", setups,
                                r->rows.size(), fmt(g.minChance * 100, 0).c_str());
        float h = std::min(420.0f, ImGui::GetTextLineHeightWithSpacing() * 2.2f * static_cast<float>(r->rows.size() + 1));
        if (!r->rows.empty() && ImGui::BeginTable("##gainersscan", 4, tflags | ImGuiTableFlags_ScrollY, ImVec2(0, h))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Market", ImGuiTableColumnFlags_WidthStretch, 0.8f);
            ImGui::TableSetupColumn("Chance in 24 h", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("What it sees", ImGuiTableColumnFlags_WidthStretch, 3.0f);
            ImGui::TableSetupColumn("Day move", ImGuiTableColumnFlags_WidthStretch, 0.6f);
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < r->rows.size(); ++i) {
                const auto& row = r->rows[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable(row.symbol.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap) &&
                    !autopilot_.enabled() && !runner_.running()) {
                    int tf2 = 5;
                    changeSeries(Category::Linear, row.symbol, tf2);
                }
                ImGui::TableNextColumn();
                chanceCell(row);
                ImGui::TableNextColumn();
                patternCell(row);
                ImGui::TableNextColumn();
                if (row.error.empty() && row.movePct > 0) ImGui::Text("%s%%", fmt(row.movePct, 1).c_str());
                else ImGui::TextDisabled("-");
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::PopID();
}

void App::drawEchoTrader() {
    auto& e = cfg_.echo;
    if (echo_ && !echo_->running() && echo_->finished()) {
        echoLast_ = echo_->status();
        echo_.reset();
    }
    const bool running = echo_ && echo_->running();
    std::optional<EchoStatus> st = echo_ ? std::optional<EchoStatus>(echo_->status()) : echoLast_;
    if (!st) st = EchoTrader::savedStatus(cfg_.env, e);
    const ImU32 warn = IM_COL32(230, 170, 60, 255);
    if (!ImGui::CollapsingHeader("Echo trader: echobot's daily trend book on a budget of its own (separate)",
                                 running || e.on ? ImGuiTreeNodeFlags_DefaultOpen : 0))
        return;
    ImGui::PushID("echotrader");
    if (running) {
        badge(st->closing ? "CLOSING" : "RUNNING", st->closing ? theme::kWarn : theme::kUp);
        ImGui::SameLine();
        ImGui::TextWrapped("%s", st->phase.c_str());
    }
    ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kTextDim));
    ImGui::TextWrapped(
        "echobot 2.0's strategy, with its default settings. Every day after the 00:00 UTC close it ranks the USDT perpetuals "
        "with 60 days of history and $20M of daily volume by their trend over 7 to 56 days, and holds the 8 strongest (long the "
        "risers, short the fallers), each sized by its own volatility. The whole book is scaled so it moves about 80%% a year, "
        "at most 3 times its money. It sizes on its budget plus what it made or lost, skips coins whose smallest order is over "
        "10%% of that (on 200 USDT: BTC, ETH and a few others), and holds only coins no other trader holds. No stops: it rebalances daily.");
    ImGui::PopStyleColor();
    const auto& m = echo::kMeasured;
    const auto& mf = echo::kMeasuredFlow;
    if (e.flow)
        wrappedColored(warn, "With order flow, replayed on Binance USDT perpetuals with a 200 USDT account (7 bps a side, real funding): " +
                             fmt(mf.yearlyPct, 0) + "% a year from April 2020 with a worst fall of " + fmt(-mf.maxDrawdownPct, 0) + "%, and " +
                             fmt(mf.heldOutYearlyPct, 0) + "% a year in 2024-26, which the choices never saw (Sharpe " + fmt(mf.heldOutSharpe, 2) +
                             ", worst fall " + fmt(-mf.heldOutDrawdownPct, 0) + "%); the trend book alone made " + fmt(mf.aloneHeldOutYearlyPct, 0) +
                             "% there and fell " + fmt(-mf.aloneHeldOutDrawdownPct, 0) + "%. From 2022 it made about " + fmt(mf.usd200PerDay, 2) +
                             " USDT a day at first, 2 USDT or more on " + std::to_string(mf.usd200DaysOver2Pct) + "% of days; its worst day lost " +
                             fmt(-mf.usd200WorstDay, 0) + " USDT. The past is no promise, and Bybit has fewer coins above the volume line.");
    else
        wrappedColored(warn, "echobot's replay on Binance USDT perpetuals (7 bps a side, real funding): " + fmt(m.yearlyPct, 0) + "% a year "
                         "from April 2020, " + fmt(m.heldOutYearlyPct, 0) + "% a year in 2025-26, which the choices never saw "
                         "(Sharpe " + fmt(m.heldOutSharpe, 2) + "), with falls of 54% from a high and a 63% loss in one day (March 2020). "
                         "A 200 USDT book since 2022 made about " + fmt(m.usd200PerDay, 2) + " USDT a day at first, 2 USDT or more on " +
                         std::to_string(m.usd200DaysOver2Pct) + "% of days; its worst day lost " + fmt(-m.usd200WorstDay, 0) +
                         " USDT. Bybit has less volume than Binance, so fewer coins pass the volume line here.");

    ImGui::SetNextItemWidth(160);
    ImGui::InputDouble("Budget (USDT)", &e.budget, 10, 100, "%.2f");
    e.budget = std::clamp(e.budget, 10.0, 1e9);
    ImGui::SameLine();
    ImGui::TextDisabled("echobot's defaults: %s%% target volatility, %d coins, daily at 00:%02d UTC, up to %sx in positions, leverage %dx",
                        fmt(e.targetVol * 100, 0).c_str(), e.topN, e.rebalanceMinute, fmt(e.maxGross, 0).c_str(), e.leverage);
    {
        // Profit lock: new profit set aside at each daily rebalance and never traded again.
        int lockIdx = e.lockShare >= 1 ? 2 : e.lockShare > 0 ? 1 : 0;
        const char* lockNames[] = {"Off (it trades all it made)", "Half of each new profit", "All profit above its budget"};
        ImGui::Checkbox("Also trade order flow", &e.flow);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The volumes come from Binance: its futures candles, or its public archive (a day behind) where those are blocked.\n"
                              "On a day they can't be had, or are over 5 days old, it trades its trend book alone.");
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kTextDim));
        ImGui::TextWrapped(
            "Order flow: in the same account and at the same risk it holds the fifth of the coins whose volume was bought most at market over "
            "the last 10 to 30 days, and shorts the fifth sold most. It then holds 40 to 50 coins in smaller sizes. It takes effect at the "
            "next rebalance.");
        ImGui::PopStyleColor();
        ImGui::SetNextItemWidth(230);
        if (ImGui::Combo("Lock profit", &lockIdx, lockNames, 3)) e.lockShare = lockIdx == 2 ? 1.0 : lockIdx == 1 ? 0.5 : 0.0;
        if (e.lockShare > 0) {
            ImGui::SameLine();
            ImGui::Checkbox("Move it to the Funding wallet", &e.lockToFunding);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("On a real Bybit account (not Demo or Paper) what it sets aside also moves from Unified Trading to\n"
                                  "the Funding wallet, where no order can use it. The API key needs the Account Transfer permission.");
        }
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kTextDim));
        if (e.flow)
            ImGui::TextWrapped(
                "Locking trades growth for safety; it does not make every day a winner: in the replay nearly half of all days and 1 month in 3 "
                "lost. With order flow, 200 USDT from 2022 to November 2026: all its money kept trading ended at %s USDT with a 39%% fall on the "
                "way; locking half of each new profit at %s (%s set aside, worst fall %s%%); locking all profit above 200 at %s (%s set aside, "
                "worst fall %s%%). Profit was set aside on about 1 day in 10.",
                fmt(mf.usd200End, 0).c_str(), fmt(mf.usd200HalfLocked, 0).c_str(), fmt(mf.usd200HalfAside, 0).c_str(),
                fmt(-mf.usd200HalfDrawdownPct, 0).c_str(), fmt(mf.usd200AllLocked, 0).c_str(), fmt(mf.usd200AllAside, 0).c_str(),
                fmt(-mf.usd200AllDrawdownPct, 0).c_str());
        else
            ImGui::TextWrapped(
                "Locking trades growth for safety; it does not make every day a winner: in the replay half of all days and 4 months in 10 lost. On "
                "200 USDT from 2022 to November 2026, all its money kept trading grew to 10,711 USDT with a 54%% fall on the way; locking "
                "half of each new profit ended at 2,863 (1,344 set aside, worst fall 37%%); locking all profit above 200 ended at 1,047 "
                "(850 set aside, worst fall 25%%). Profit was set aside on about 1 day in 20.");
        ImGui::PopStyleColor();
    }

    // ---- Actions
    if (echoPreview_.busy()) {
        ImGui::ProgressBar(echoPreview_.progress(), ImVec2(-90, 0), echoPreview_.status().c_str());
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(-1, 0))) echoPreview_.cancel();
    } else {
        if (ImGui::Button("Today's picks (no trading)")) {
            double money = e.budget;
            const Account a = broker_->account();
            if (a.valid && a.equity > 0) money = std::min(money, a.equity);
            echoPreview_.start(bybit::endpointsFor(cfg_.env).marketRest, e, money);
        }
        ImGui::SameLine();
        if (running) {
            if (st->settings.budget != e.budget || st->settings.lockShare != e.lockShare ||
                st->settings.lockToFunding != e.lockToFunding || st->settings.flow != e.flow) {
                if (ImGui::Button(st->settings.budget != e.budget ? "Apply the budget"
                                  : st->settings.flow != e.flow   ? (e.flow ? "Turn order flow on" : "Turn order flow off")
                                                                  : "Apply the profit lock"))
                    echo_->setSettings(e);
                ImGui::SameLine();
            }
            if (ImGui::Button("Rebalance now")) echo_->rebalanceNow();
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(IM_COL32(150, 50, 50, 255)));
            if (ImGui::Button("Stop and close its positions")) {
                e.on = false;
                echo_->closeAll();
            }
            ImGui::PopStyleColor();
            ImGui::SameLine();
            if (ImGui::Button("Pause (keep positions)")) {
                e.on = false;
                stopEcho("paused by you");
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Its positions stay open without stops until you start it again or close them.");
        } else {
            std::string label = std::string("Start the Echo trader on ") + envLabel(cfg_.env);
            ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(cfg_.env == TradeEnv::Live ? IM_COL32(150, 50, 50, 255)
                                                                                         : IM_COL32(40, 120, 90, 255)));
            if (ImGui::Button(label.c_str())) {
                if (cfg_.env == TradeEnv::Live) armEchoOpen_ = true;
                else startEcho();
            }
            ImGui::PopStyleColor();
            if (st && !st->holdings.empty()) {
                ImGui::SameLine();
                if (ImGui::Button("Close its positions")) {
                    stopEcho("");
                    echo_ = std::make_unique<EchoTrader>(broker_, bybit::endpointsFor(cfg_.env).marketRest, cfg_, claims_);
                    echo_->startClosing();
                }
            }
        }
    }

    ImGuiTableFlags tflags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV;
    if (st) {
        const double budget = st->settings.budget;
        const double pnl = st->value - budget;
        ImGui::SeparatorText("Its money");
        ImGui::TextColored(theme::v4(pnl >= 0 ? theme::kUp : theme::kDown), "%s USDT (%s%s USDT, %s%% on its budget of %s)",
                           fmt(st->value, 2).c_str(), pnl >= 0 ? "+" : "", fmt(pnl, 2).c_str(),
                           (budget > 0 ? (pnl >= 0 ? "+" : "") + fmt(pnl / budget * 100, 1) : std::string("0")).c_str(),
                           fmt(budget, 2).c_str());
        if (st->locked > 0 || st->settings.lockShare > 0) {
            ImGui::TextColored(theme::v4(theme::kUp), "Set aside %s USDT, never traded again%s; it trades %s USDT",
                               fmt(st->locked, 2).c_str(),
                               st->lockedOut > 0 ? (" (" + fmt(st->lockedOut, 2) + " moved to the Funding wallet)").c_str() : "",
                               fmt(st->trading, 2).c_str());
            if (st->lastLockAt > 0)
                ImGui::TextDisabled("Last set aside %s USDT on %s; new profit counts above %s USDT", fmt(st->lastLocked, 2).c_str(),
                                    fmtTime(st->lastLockAt, true).c_str(), fmt(st->lockMark > 0 ? st->lockMark : budget, 2).c_str());
        }
        const double dd = st->highValue > 0 ? std::max(0.0, (st->highValue - st->value) / st->highValue * 100) : 0.0;
        ImGui::TextDisabled("High %s USDT, %s%% below it; fees about %s USDT%s", fmt(st->highValue, 2).c_str(), fmt(dd, 1).c_str(),
                            fmt(st->feesPaid, 2).c_str(),
                            cfg_.env == TradeEnv::Paper ? "" : (", funding about " + fmt(st->fundingPaid, 2) + " USDT").c_str());
        const auto& t = st->targets;
        if (st->lastRebalance > 0)
            ImGui::TextDisabled("Last rebalance %s on the %s close: %d of %d markets passed, %d long, %d short, %sx its money, "
                                "volatility scale %s%s",
                                fmtTime(st->lastRebalance, true).c_str(), t.asof.c_str(), t.eligible, t.universe, t.longs, t.shorts,
                                fmt(t.gross, 2).c_str(), fmt(t.scale, 2).c_str(),
                                st->lastFailed ? (", " + std::to_string(st->lastFailed) + " orders FAILED").c_str() : "");
        if (t.flowUsed)
            ImGui::TextDisabled("Order flow: %d coins ranked on Binance's volumes to %s", t.flowCoins, t.flowAsof.c_str());
        else if (!t.flowNote.empty())
            ImGui::TextColored(theme::v4(theme::kWarn), "The last rebalance was without order flow: %s", t.flowNote.c_str());
        if (!t.skipped.empty()) {
            std::string list;
            for (size_t i = 0; i < t.skipped.size() && i < 12; ++i) list += (i ? ", " : "") + t.skipped[i];
            if (t.skipped.size() > 12) list += ", ...";
            ImGui::TextDisabled("Left out: %s", list.c_str());
        }
        if (running && st->nextRebalance > 0)
            ImGui::TextDisabled("Next rebalance %s", fmtTime(st->nextRebalance, true).c_str());
        if (!st->holdings.empty() && ImGui::BeginTable("##echoholds", t.flowUsed ? 6 : 5, tflags)) {
            for (const char* h : {"Market", "Side", "Value (USDT)", "Target (USDT)", "P&L"}) ImGui::TableSetupColumn(h);
            if (t.flowUsed) ImGui::TableSetupColumn("Held for", 0, 2.2f);
            ImGui::TableHeadersRow();
            for (const auto& h : st->holdings) {
                ImGui::PushID(h.symbol.c_str());
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable((h.symbol + " 1D").c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap) &&
                    !autopilot_.enabled() && !runner_.running())
                    openTradeChart(h.symbol);
                ImGui::TableNextColumn();
                ImGui::TextColored(theme::v4(h.qty > 0 ? theme::kUp : theme::kDown), "%s", h.qty > 0 ? "long" : "short");
                ImGui::TableNextColumn();
                const double mark = h.mark > 0 ? h.mark : h.entry;
                ImGui::Text("%s", fmt(std::fabs(h.qty * mark), 2).c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%s", fmt(std::fabs(h.target * st->trading), 2).c_str());
                ImGui::TableNextColumn();
                ImGui::TextColored(theme::v4(h.upnl >= 0 ? theme::kUp : theme::kDown), "%s%s", h.upnl >= 0 ? "+" : "", fmt(h.upnl, 2).c_str());
                if (t.flowUsed) {
                    ImGui::TableNextColumn();
                    if (auto w = t.why.find(h.symbol); w != t.why.end()) ImGui::TextDisabled("%s", echo::whyText(w->second).c_str());
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (!st->log.empty() && ImGui::TreeNode("Its log")) {
            ImGui::BeginChild("##echolog", ImVec2(0, 180), ImGuiChildFlags_Borders);
            for (size_t i = st->log.size(); i-- > 0;) ImGui::TextWrapped("%s", st->log[i].c_str());
            ImGui::EndChild();
            ImGui::TreePop();
        }
    }

    // ---- Today's picks
    if (auto r = echoPreview_.result()) {
        const auto& t = r->targets;
        ImGui::SeparatorText(("Today's picks for " + fmt(r->money, 2) + " USDT, " + fmtTime(r->finishedAt, true)).c_str());
        if (!t.error.empty()) {
            ImGui::TextColored(theme::v4(theme::kDown), "%s", t.error.c_str());
        } else {
            ImGui::TextDisabled("On the %s close: %d of %d markets passed, %sx its money in positions, volatility scale %s, %zu coins left out",
                                t.asof.c_str(), t.eligible, t.universe, fmt(t.gross, 2).c_str(), fmt(t.scale, 2).c_str(), t.skipped.size());
            std::vector<std::pair<std::string, double>> w(t.weights.begin(), t.weights.end());
            std::sort(w.begin(), w.end(), [](const auto& a, const auto& b) { return std::fabs(a.second) > std::fabs(b.second); });
            if (t.flowUsed)
                ImGui::TextDisabled("Order flow: %d coins ranked on Binance's volumes to %s", t.flowCoins, t.flowAsof.c_str());
            else if (!t.flowNote.empty())
                ImGui::TextColored(theme::v4(theme::kWarn), "Without order flow: %s", t.flowNote.c_str());
            if (!w.empty() && ImGui::BeginTable("##echopicks", t.flowUsed ? 4 : 3, tflags)) {
                for (const char* h : {"Market", "Side", "Size (USDT)"}) ImGui::TableSetupColumn(h);
                if (t.flowUsed) ImGui::TableSetupColumn("Held for", 0, 2.2f);
                ImGui::TableHeadersRow();
                for (const auto& [sym, x] : w) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(sym.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextColored(theme::v4(x > 0 ? theme::kUp : theme::kDown), "%s", x > 0 ? "long" : "short");
                    ImGui::TableNextColumn();
                    ImGui::Text("%s", fmt(std::fabs(x) * r->money, 2).c_str());
                    if (t.flowUsed) {
                        ImGui::TableNextColumn();
                        if (auto y = t.why.find(sym); y != t.why.end()) ImGui::TextDisabled("%s", echo::whyText(y->second).c_str());
                    }
                }
                ImGui::EndTable();
            }
        }
    }
    ImGui::PopID();
}

}  // namespace cw
