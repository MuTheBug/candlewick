// Claude panels: on-demand chart analysis and the autopilot.
#include <imgui.h>
#include <misc/imgui_stdlib.h>

#include <algorithm>
#include <cmath>

#include "ai/prompt.hpp"
#include "app/app.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

void App::startAnalysis() {
    if (analyst_.busy()) return;
    if (md_.candles().size() < 30) {
        logWarn("not enough candles loaded yet for an analysis");
        return;
    }
    MarketSnapshot m;
    m.category = md_.category();
    m.symbol = md_.symbol();
    m.tf = md_.timeframe();
    m.candles = md_.candles();
    m.ticker = md_.ticker();
    if (const Instrument* ins = md_.currentInstrument()) m.ins = *ins;
    else m.ins.symbol = m.symbol;
    m.chartIndicators = cfg_.chart.indicators;

    AccountSnapshot a;
    bool withAcct = includeAccount_ && md_.category() == Category::Linear;
    if (withAcct) {
        a.env = broker_->env();
        a.account = broker_->account();
        for (auto& p : broker_->positionsFor(m.symbol)) a.position = p;
        for (auto& o : broker_->openOrders())
            if (o.symbol == m.symbol) a.orders.push_back(o);
    }

    ClaudeRequest req;
    req.cliPath = cfg_.claude.cliPath;
    req.model = cfg_.claude.model;
    req.effort = cfg_.claude.effort;
    req.timeoutSec = cfg_.claude.timeoutSec;
    req.maxBudgetUsd = cfg_.claude.maxBudgetUsd;
    req.systemPrompt = analysisSystemPrompt();
    req.prompt = buildAnalysisPrompt(m, withAcct ? &a : nullptr, cfg_.claude.candlesInPrompt, trim(question_));
    pendingQuestion_ = trim(question_);
    pendingSymbol_ = m.symbol;
    pendingTf_ = m.tf.label;
    analyst_.start(std::move(req));
    logAI("asking Claude to analyze " + m.symbol + " " + m.tf.label);
}

void App::pollAnalysis() {
    auto res = analyst_.take();
    if (!res) return;
    Analysis a;
    a.time = nowSeconds();
    a.symbol = pendingSymbol_;
    a.timeframe = pendingTf_;
    a.question = pendingQuestion_;
    a.cost = res->costUsd;
    a.seconds = res->durationSec;
    if (res->ok) a.text = res->text;
    else a.error = res->error;
    analyses_.push_back(a);
    if (analyses_.size() > 40) analyses_.erase(analyses_.begin());
    analysisShown_ = static_cast<int>(analyses_.size()) - 1;
    if (res->ok) {
        logAI("analysis ready (" + fmt(a.seconds, 0) + " s)");
        std::string md = "\n\n---\n## " + a.symbol + " " + a.timeframe + " - " + fmtTime(a.time, true) +
                         (a.question.empty() ? "" : "\nQ: " + a.question) + "\n\n" + a.text + "\n";
        appendLine(dataDir() + "/analyses.md", md);
    } else {
        logError("analysis failed: " + a.error);
    }
}

void App::renderMarkdown(const std::string& text) {
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        // Strip bold markers; the font has no inline styling.
        for (size_t p; (p = line.find("**")) != std::string::npos;) line.erase(p, 2);
        std::string t = trim(line);
        if (t.empty()) {
            ImGui::Spacing();
            if (end == text.size()) break;
            continue;
        }
        if (t[0] == '#') {
            size_t h = t.find_first_not_of('#');
            std::string title = trim(t.substr(h == std::string::npos ? t.size() : h));
            ImGui::Spacing();
            ImGui::PushFont(fonts_.bold, 0.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kAccent));
            ImGui::TextWrapped("%s", title.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
        } else if (t.rfind("- ", 0) == 0 || t.rfind("* ", 0) == 0) {
            size_t indent = line.find_first_not_of(' ');
            if (indent >= 2) ImGui::Indent(16);
            ImGui::Bullet();
            ImGui::TextWrapped("%s", t.substr(2).c_str());
            if (indent >= 2) ImGui::Unindent(16);
        } else if (t == "---") {
            ImGui::Separator();
        } else {
            ImGui::TextWrapped("%s", t.c_str());
        }
        if (end == text.size()) break;
    }
}

void App::drawClaudeTab() {
    ImGui::TextDisabled("Model: %s   effort: %s", cfg_.claude.model.empty() ? "CLI default" : cfg_.claude.model.c_str(),
                        cfg_.claude.effort.empty() ? "default" : cfg_.claude.effort.c_str());
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextMultiline("##question", &question_, ImVec2(-1, ImGui::GetTextLineHeight() * 3.2f));
    if (question_.empty() && !ImGui::IsItemActive()) {
        ImVec2 p = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 8, p.y + 5), theme::kTextDim,
                                            "Optional question, e.g. \"Where would a long be invalidated?\"");
    }
    if (md_.category() == Category::Linear) ImGui::Checkbox("Include my account and position", &includeAccount_);
    if (analyst_.busy()) {
        ImGui::Text("Claude is analyzing %s %s... %.0f s", pendingSymbol_.c_str(), pendingTf_.c_str(),
                    analyst_.elapsed());
        ImGui::SameLine();
        if (ImGui::SmallButton("Cancel")) analyst_.cancel();
    } else {
        std::string label = "Analyze " + md_.symbol() + " " + md_.timeframe().label;
        if (ImGui::Button(label.c_str(), ImVec2(-1, 0))) startAnalysis();
    }

    if (analyses_.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped(
            "Claude reads the candles on screen (%d most recent), key indicators, your chart's indicators and, if "
            "ticked, your position. It answers with trend, levels, momentum and scenarios. Results are also saved "
            "to %s/analyses.md.",
            cfg_.claude.candlesInPrompt, dataDir().c_str());
        return;
    }
    ImGui::Separator();
    analysisShown_ = std::clamp(analysisShown_, 0, static_cast<int>(analyses_.size()) - 1);
    const Analysis& cur = analyses_[static_cast<size_t>(analysisShown_)];
    std::string title = cur.symbol + " " + cur.timeframe + "  " + fmtTime(cur.time, true);
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##hist", title.c_str())) {
        for (int i = static_cast<int>(analyses_.size()) - 1; i >= 0; --i) {
            const auto& a = analyses_[static_cast<size_t>(i)];
            std::string t = a.symbol + " " + a.timeframe + "  " + fmtTime(a.time, true) + (a.error.empty() ? "" : " (failed)");
            if (ImGui::Selectable((t + "##" + std::to_string(i)).c_str(), i == analysisShown_)) analysisShown_ = i;
        }
        ImGui::EndCombo();
    }
    ImGui::TextDisabled("%.0f s%s", cur.seconds, cur.cost > 0 ? ("   cost $" + fmt(cur.cost, 4)).c_str() : "");
    if (!cur.question.empty()) ImGui::TextWrapped("Q: %s", cur.question.c_str());
    ImGui::BeginChild("##analysis", ImVec2(0, 0), ImGuiChildFlags_Borders);
    if (!cur.error.empty()) ImGui::TextColored(theme::v4(theme::kDown), "%s", cur.error.c_str());
    else renderMarkdown(cur.text);
    ImGui::EndChild();
}

void App::drawAutopilotTab() {
    ImGui::BeginChild("##apScroll", ImVec2(0, 0));
    const bool on = autopilot_.enabled();
    const bool live = cfg_.env == TradeEnv::Live;

    if (live) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kDown));
        ImGui::TextWrapped("LIVE account: the autopilot trades real money.");
        ImGui::PopStyleColor();
    }
    ImGui::TextWrapped(
        "Each run sends the chart to Claude, which answers with one decision (hold, open long/short, close, move "
        "stops). Candlewick's risk limits then approve, shrink or reject it before anything is sent.");

    ImGui::PushFont(fonts_.bold, ImGui::GetFontSize() * 1.1f);
    ImGui::TextColored(theme::v4(on ? theme::kUp : theme::kTextDim), on ? "ON" : "OFF");
    ImGui::PopFont();
    ImGui::SameLine();
    if (on) ImGui::Text("%s %s - %s", autopilot_.symbol().c_str(), kTimeframes[static_cast<size_t>(autopilot_.tfIndex())].label,
                        autopilot_.status().c_str());
    else if (!autopilot_.haltReason().empty()) ImGui::TextColored(theme::v4(theme::kWarn), "%s", autopilot_.haltReason().c_str());

    bool canStart = md_.category() == Category::Linear && md_.currentInstrument() && md_.candles().size() >= 60;
    if (!on) {
        ImGui::BeginDisabled(!canStart);
        std::string label = "Start autopilot on " + md_.symbol() + " " + md_.timeframe().label;
        ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(IM_COL32(40, 120, 90, 255)));
        if (ImGui::Button(label.c_str(), ImVec2(-1, 0))) {
            if (live) {
                confirmText_.clear();
                armAutopilotOpen_ = true;
            } else {
                autopilot_.enable(md_, broker_->account().equity);
            }
        }
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        if (md_.category() != Category::Linear) ImGui::TextDisabled("Switch to a USDT Perpetual chart to use the autopilot.");
    } else {
        float w = ImGui::GetContentRegionAvail().x;
        ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(IM_COL32(150, 50, 50, 255)));
        if (ImGui::Button("Stop autopilot", ImVec2(w / 2 - 3, 0))) autopilot_.disable("stopped by you");
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 6);
        if (autopilot_.busy()) {
            if (ImGui::Button("Cancel request", ImVec2(-1, 0))) autopilot_.cancelRequest();
        } else if (ImGui::Button("Run now", ImVec2(-1, 0))) {
            autopilot_.runNow();
        }
    }
    ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(IM_COL32(90, 30, 30, 255)));
    if (ImGui::Button("STOP ALL: stop autopilot, cancel orders, close positions", ImVec2(-1, 0))) panicOpen_ = true;
    ImGui::PopStyleColor();

    if (autopilot_.dayStartEquity() > 0) {
        Account a = broker_->account();
        double day = a.valid ? a.equity - autopilot_.dayStartEquity() : 0;
        ImGui::TextDisabled("Today: %d trades, PnL", autopilot_.tradesToday());
        ImGui::SameLine();
        ImGui::TextColored(theme::v4(day >= 0 ? theme::kUp : theme::kDown), "%s%s USDT", day >= 0 ? "+" : "", fmt(day, 2).c_str());
    }
    if (autopilot_.totalCost() > 0) ImGui::TextDisabled("Claude usage this session: $%s", fmt(autopilot_.totalCost(), 4).c_str());

    // Latest decision.
    const auto& events = autopilot_.events();
    if (!events.empty()) {
        const auto& e = events.back();
        ImGui::SeparatorText("Latest decision");
        ImGui::TextDisabled("%s  %s %s", fmtTime(e.time, cfg_.chart.localTime, true).c_str(), e.symbol.c_str(),
                            e.timeframe.c_str());
        if (e.hasDecision) {
            ImU32 col = theme::kText;
            if (e.decision.action == AiAction::OpenLong) col = theme::kUp;
            else if (e.decision.action == AiAction::OpenShort || e.decision.action == AiAction::Close) col = theme::kDown;
            ImGui::PushFont(fonts_.bold, 0.0f);
            ImGui::TextColored(theme::v4(col), "%s", toUpper(actionName(e.decision.action)).c_str());
            ImGui::PopFont();
            ImGui::SameLine();
            ImGui::Text("confidence %.0f%%", e.decision.confidence * 100);
            if (e.decision.action == AiAction::OpenLong || e.decision.action == AiAction::OpenShort ||
                e.decision.action == AiAction::UpdateStops) {
                int pd = md_.currentInstrument() ? decimalsOf(md_.currentInstrument()->tickSizeStr) : 2;
                ImGui::TextDisabled("size %s USDT  %dx  SL %s  TP %s", fmt(e.decision.sizeUsdt, 2).c_str(), e.decision.leverage,
                                    e.decision.stopLoss > 0 ? fmt(e.decision.stopLoss, pd).c_str() : "-",
                                    e.decision.takeProfit > 0 ? fmt(e.decision.takeProfit, pd).c_str() : "-");
            }
            ImGui::TextWrapped("%s", e.decision.reasoning.c_str());
        }
        ImGui::TextColored(theme::v4(theme::kAccent), "Risk check: %s", e.verdict.c_str());
        if (!e.execution.empty()) ImGui::TextWrapped("Execution: %s", e.execution.c_str());
        if (!e.error.empty()) ImGui::TextColored(theme::v4(theme::kDown), "%s", e.error.c_str());
    }

    // Settings.
    ImGui::SeparatorText("Schedule");
    int cad = static_cast<int>(cfg_.autopilot.cadence);
    if (ImGui::RadioButton("When each candle closes", cad == 0)) cfg_.autopilot.cadence = Cadence::OnCandleClose;
    if (ImGui::RadioButton("Every", cad == 1)) cfg_.autopilot.cadence = Cadence::EveryNMinutes;
    ImGui::SameLine();
    ImGui::SetNextItemWidth(140);
    ImGui::SliderInt("minutes", &cfg_.autopilot.everyMinutes, 5, 240);
    if (cfg_.autopilot.cadence == Cadence::OnCandleClose && md_.timeframe().seconds < 900)
        ImGui::TextColored(theme::v4(theme::kWarn), "Short timeframes mean many Claude calls (and fees).");

    ImGui::SeparatorText("Risk limits (enforced by Candlewick)");
    ImGui::BeginDisabled(on);
    auto& l = cfg_.autopilot.limits;
    float iw = 150;
    ImGui::SetNextItemWidth(iw);
    ImGui::InputDouble("Max position (USDT)", &l.maxPositionUsdt, 10, 100, "%.2f");
    ImGui::SetNextItemWidth(iw);
    ImGui::SliderInt("Max leverage", &l.maxLeverage, 1, 25, "%dx");
    ImGui::SetNextItemWidth(iw);
    ImGui::InputDouble("Max loss per trade (% equity)", &l.maxRiskPerTradePct, 0.1, 0.5, "%.2f");
    ImGui::SetNextItemWidth(iw);
    ImGui::InputDouble("Daily loss limit (%)", &l.maxDailyLossPct, 0.5, 1, "%.2f");
    ImGui::SetNextItemWidth(iw);
    ImGui::SliderInt("Max trades per day", &l.maxTradesPerDay, 1, 50);
    ImGui::SetNextItemWidth(iw);
    float conf = static_cast<float>(l.minConfidence);
    if (ImGui::SliderFloat("Min confidence", &conf, 0.0f, 1.0f, "%.2f")) l.minConfidence = conf;
    ImGui::SetNextItemWidth(iw);
    ImGui::InputDouble("Min reward/risk", &l.minRewardRisk, 0.1, 0.5, "%.2f");
    ImGui::Checkbox("Require stop-loss", &l.requireStopLoss);
    ImGui::SameLine();
    ImGui::Checkbox("Allow shorts", &l.allowShorts);
    l.maxPositionUsdt = std::max(0.0, l.maxPositionUsdt);
    l.maxRiskPerTradePct = std::clamp(l.maxRiskPerTradePct, 0.01, 100.0);
    l.maxDailyLossPct = std::clamp(l.maxDailyLossPct, 0.1, 100.0);
    l.minRewardRisk = std::max(0.0, l.minRewardRisk);
    ImGui::EndDisabled();
    if (on) ImGui::TextDisabled("Stop the autopilot to change limits.");

    ImGui::SeparatorText("Your strategy notes for Claude");
    ImGui::InputTextMultiline("##strategy", &cfg_.claude.extraInstructions, ImVec2(-1, ImGui::GetTextLineHeight() * 5));
    ImGui::TextDisabled("Optional. E.g. \"Trend-follow only; trade with the EMA50 slope; avoid funding times.\"");
    ImGui::EndChild();
}

void App::drawAutopilotJournal() {
    const auto& events = autopilot_.events();
    if (events.empty()) {
        ImGui::TextDisabled("No autopilot decisions yet. Every decision is also saved to %s/journal.jsonl",
                            dataDir().c_str());
        return;
    }
    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp |
                            ImGuiTableFlags_BordersInnerV;
    if (!ImGui::BeginTable("##journal", 7, flags)) return;
    for (const char* h : {"Time", "Market", "Action", "Conf.", "Risk check", "Execution", "Cost"}) ImGui::TableSetupColumn(h);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    for (auto it = events.rbegin(); it != events.rend(); ++it) {
        const auto& e = *it;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", fmtTime(e.time, cfg_.chart.localTime, true).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s %s", e.symbol.c_str(), e.timeframe.c_str());
        ImGui::TableNextColumn();
        if (e.hasDecision) {
            ImGui::TextUnformatted(actionName(e.decision.action));
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(520);
                ImGui::TextUnformatted(e.decision.reasoning.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        } else {
            ImGui::TextColored(theme::v4(theme::kDown), "%s", e.error.empty() ? "-" : "error");
            if (!e.error.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", e.error.c_str());
        }
        ImGui::TableNextColumn();
        if (e.hasDecision) ImGui::Text("%.0f%%", e.decision.confidence * 100);
        ImGui::TableNextColumn();
        ImGui::TextWrapped("%s", e.verdict.c_str());
        ImGui::TableNextColumn();
        ImGui::TextWrapped("%s", e.execution.c_str());
        ImGui::TableNextColumn();
        if (e.costUsd > 0) ImGui::TextDisabled("$%s", fmt(e.costUsd, 4).c_str());
    }
    ImGui::EndTable();
}

}  // namespace cw
