// Claude panels: chart analysis, strategy suggestions with drawn examples,
// and the autopilot.
#include <imgui.h>
#include <misc/imgui_stdlib.h>

#include <algorithm>
#include <cmath>

#include "ai/prompt.hpp"
#include "ai/strategy.hpp"
#include "app/app.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

namespace {
constexpr ImU32 kClaudeColor = IM_COL32(190, 150, 255, 255);
}

// Everything on screen for this market: candles, ticker, instrument, the
// user's indicators, the live order book and the latest trades.
MarketSnapshot App::marketSnapshot() const {
    MarketSnapshot m;
    m.category = md_.category();
    m.symbol = md_.symbol();
    m.tf = md_.timeframe();
    m.candles = md_.candles();
    m.ticker = md_.ticker();
    if (const Instrument* ins = md_.currentInstrument()) m.ins = *ins;
    else m.ins.symbol = m.symbol;
    m.chartIndicators = cfg_.chart.indicators;
    m.bids = md_.bids(25);
    m.asks = md_.asks(25);
    const auto& tr = md_.trades();
    m.trades.assign(tr.begin(), tr.begin() + static_cast<long>(std::min<size_t>(tr.size(), 200)));
    return m;
}

AccountSnapshot App::accountSnapshot() const {
    AccountSnapshot a;
    a.env = broker_->env();
    a.account = broker_->account();
    for (auto& p : broker_->positionsFor(md_.symbol())) a.position = p;
    for (auto& o : broker_->openOrders())
        if (o.symbol == md_.symbol()) a.orders.push_back(o);
    return a;
}

void App::startAnalysis() {
    if (analyst_.busy()) return;
    if (md_.candles().size() < 30) {
        logWarn("not enough candles loaded yet for an analysis");
        return;
    }
    MarketSnapshot m = marketSnapshot();
    bool withAcct = includeAccount_ && md_.category() == Category::Linear;
    AccountSnapshot a = accountSnapshot();

    ClaudeRequest req = aiRequest(cfg_);
    req.systemPrompt = analysisSystemPrompt();
    req.prompt = buildAnalysisPrompt(m, withAcct ? &a : nullptr, cfg_.claude.candlesInPrompt, trim(question_));
    pendingQuestion_ = trim(question_);
    pendingSymbol_ = m.symbol;
    pendingTf_ = m.tf.label;
    pendingCategory_ = m.category;
    pendingStrategy_ = false;
    analyst_.start(std::move(req));
    devTab_ = "claude";
    devFrames_ = 0;
    logAI("asking " + aiName(cfg_) + " to analyze " + m.symbol + " " + m.tf.label);
}

void App::startStrategy() {
    if (analyst_.busy()) return;
    if (md_.candles().size() < 100) {
        logWarn("load at least 100 candles before asking for a strategy");
        return;
    }
    MarketSnapshot m = marketSnapshot();
    bool withAcct = includeAccount_ && md_.category() == Category::Linear;
    AccountSnapshot a = accountSnapshot();
    std::vector<std::string> ids;
    for (const auto& d : ind::registry()) ids.push_back(d.id);

    ClaudeRequest req = aiRequest(cfg_);
    req.timeoutSec = std::max(cfg_.claude.timeoutSec, 300);
    req.maxBudgetUsd = cfg_.claude.maxBudgetUsd > 0 ? std::max(cfg_.claude.maxBudgetUsd, 2.0) : 0;
    req.systemPrompt = strategySystemPrompt();
    req.jsonSchema = strategySchema(ids);
    // Examples need room to play out, so send more history than for an analysis.
    req.prompt = buildStrategyPrompt(m, withAcct ? &a : nullptr, std::max(cfg_.claude.candlesInPrompt, 300),
                                     trim(question_));
    pendingQuestion_ = trim(question_);
    pendingSymbol_ = m.symbol;
    pendingTf_ = m.tf.label;
    pendingCategory_ = m.category;
    pendingStrategy_ = true;
    pendingCandles_ = m.candles;
    pendingTfSeconds_ = m.tf.seconds;
    analyst_.start(std::move(req));
    devTab_ = "claude";
    devFrames_ = 0;
    logAI("asking " + aiName(cfg_) + " for a strategy on " + m.symbol + " " + m.tf.label);
}

void App::pollAnalysis() {
    auto res = analyst_.take();
    if (!res) return;
    Analysis a;
    a.time = nowSeconds();
    a.symbol = pendingSymbol_;
    a.timeframe = pendingTf_;
    a.category = pendingCategory_;
    a.question = pendingQuestion_;
    a.cost = res->costUsd;
    a.seconds = res->durationSec;
    a.isStrategy = pendingStrategy_;
    if (!res->ok) {
        a.error = res->error;
    } else if (pendingStrategy_) {
        std::string err;
        a.raw = res->structured;
        a.strategy = parseStrategy(res->structured, &err);
        if (!a.strategy) {
            a.error = "The strategy could not be read: " + err;
        } else {
            verifyExamples(*a.strategy, pendingCandles_, pendingTfSeconds_);
            a.verified = true;
        }
    } else {
        a.text = res->text;
    }
    pendingCandles_.clear();
    analyses_.push_back(std::move(a));
    if (analyses_.size() > 40) analyses_.erase(analyses_.begin());
    analysisShown_ = static_cast<int>(analyses_.size()) - 1;
    Analysis& cur = analyses_.back();
    saveHistory();
    if (!cur.error.empty()) {
        logError(aiName(cfg_) + ": " + cur.error);
        return;
    }
    if (cur.isStrategy) {
        ExampleStats st = exampleStats(*cur.strategy);
        logAI("strategy \"" + cur.strategy->name + "\" ready: " + std::to_string(cur.strategy->examples.size()) +
              " examples (" + std::to_string(st.wins) + " won, " + std::to_string(st.losses) + " lost when checked)");
        std::string md = "\n\n---\n## Strategy: " + cur.strategy->name + " (" + cur.symbol + " " + cur.timeframe + ", " +
                         fmtTime(cur.time, true) + ")\n\n" + cur.strategy->summary + "\n\n" +
                         strategyAsNotes(*cur.strategy) + "\n";
        appendLine(dataDir() + "/analyses.md", md);
    } else {
        logAI("analysis ready (" + fmt(cur.seconds, 0) + " s)");
        std::string md = "\n\n---\n## " + cur.symbol + " " + cur.timeframe + " - " + fmtTime(cur.time, true) +
                         (cur.question.empty() ? "" : "\nQ: " + cur.question) + "\n\n" + cur.text + "\n";
        appendLine(dataDir() + "/analyses.md", md);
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

// Claude results are kept in claude_history.json so they survive restarts.
void App::saveHistory() const {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& a : analyses_) {
        arr.push_back({{"time", a.time},
                       {"symbol", a.symbol},
                       {"timeframe", a.timeframe},
                       {"category", static_cast<int>(a.category)},
                       {"question", a.question},
                       {"text", a.text},
                       {"error", a.error},
                       {"cost", a.cost},
                       {"seconds", a.seconds},
                       {"isStrategy", a.isStrategy},
                       {"strategy", a.raw}});
    }
    writeFile(dataDir() + "/claude_history.json", arr.dump(1));
}

void App::loadHistory() {
    auto text = readFile(dataDir() + "/claude_history.json");
    if (!text) return;
    try {
        for (const auto& j : nlohmann::json::parse(*text)) {
            Analysis a;
            a.time = j.value("time", 0.0);
            a.symbol = j.value("symbol", std::string());
            a.timeframe = j.value("timeframe", std::string());
            a.category = static_cast<Category>(j.value("category", 1));
            a.question = j.value("question", std::string());
            a.text = j.value("text", std::string());
            a.error = j.value("error", std::string());
            a.cost = j.value("cost", 0.0);
            a.seconds = j.value("seconds", 0.0);
            a.isStrategy = j.value("isStrategy", false);
            if (a.isStrategy && j.contains("strategy") && j["strategy"].is_object()) {
                a.raw = j["strategy"];
                std::string err;
                a.strategy = parseStrategy(a.raw, &err);
            }
            analyses_.push_back(std::move(a));
        }
        analysisShown_ = static_cast<int>(analyses_.size()) - 1;
    } catch (const std::exception& e) {
        logWarn(std::string("claude_history.json unreadable: ") + e.what());
    }
}

// Re-checks a saved strategy's examples once its chart has candles loaded.
void App::ensureVerified() {
    if (analysisShown_ < 0 || analysisShown_ >= static_cast<int>(analyses_.size())) return;
    Analysis& a = analyses_[static_cast<size_t>(analysisShown_)];
    if (!a.isStrategy || !a.strategy) return;
    bool onThisChart = a.symbol == md_.symbol() && a.timeframe == md_.timeframe().label && a.category == md_.category();
    if (!a.verified && onThisChart && md_.candles().size() >= 100 && !md_.loading()) {
        verifyExamples(*a.strategy, md_.candles(), md_.timeframe().seconds);
        a.verified = true;
    }
    if (devFocus_ >= 0 && a.verified && onThisChart && devFocus_ < static_cast<int>(a.strategy->examples.size())) {
        const auto& e = a.strategy->examples[static_cast<size_t>(devFocus_)];
        a.highlight = devFocus_;
        if (e.entryFound) chart_.focusTime(e.entryTime, e.result != 0 ? e.resultTime : nowSeconds());
        devFocus_ = -1;
    }
}

// Claude's drawings for the strategy on screen, if it belongs to this chart.
bool App::buildOverlay(StrategyOverlay& out) const {
    if (analysisShown_ < 0 || analysisShown_ >= static_cast<int>(analyses_.size())) return false;
    const Analysis& a = analyses_[static_cast<size_t>(analysisShown_)];
    if (!a.isStrategy || !a.strategy || !a.showOnChart || !a.verified) return false;
    if (a.symbol != md_.symbol() || a.timeframe != md_.timeframe().label || a.category != md_.category()) return false;
    const Strategy& s = *a.strategy;
    for (size_t i = 0; i < s.examples.size() && cfg_.chart.showAiTrades; ++i) {
        const StrategyExample& e = s.examples[i];
        if (!e.entryFound) continue;
        ExampleTrade t;
        t.isLong = e.isLong;
        t.entryTime = e.entryTime;
        t.entryPrice = e.entry;
        t.stopLoss = e.stopLoss;
        t.takeProfit = e.takeProfit;
        // Draw what really happened in the candles, not what Claude claimed.
        t.exitTime = e.result != 0 ? e.resultTime : 0;
        t.exitPrice = e.result != 0 ? e.resultPrice : 0;
        t.result = e.result;
        t.valid = e.stopsValid && e.entryTraded;
        char r[32];
        std::snprintf(r, sizeof(r), "%+.1fR", e.rMultiple);
        t.label = "#" + std::to_string(i + 1) + " " + (e.isLong ? "LONG " : "SHORT ") +
                  (!t.valid ? "failed check" : e.result > 0 ? std::string("target ") + r
                                              : e.result < 0 ? std::string("stop ") + r
                                                             : std::string("open ") + r);
        out.trades.push_back(t);
        if (static_cast<int>(i) == a.highlight) out.highlight = static_cast<int>(out.trades.size()) - 1;
    }
    if (cfg_.chart.showAiLevels)
        for (const auto& l : s.levels) out.levels.push_back({l.price, l.label});
    if (cfg_.chart.showAiSetup && (s.setup.bias == "long" || s.setup.bias == "short") && s.setup.entry > 0) {
        out.hasSetup = true;
        out.setupLong = s.setup.bias == "long";
        out.setupEntry = s.setup.entry;
        out.setupStop = s.setup.stopLoss;
        out.setupTarget = s.setup.takeProfit;
    }
    return true;
}

void App::drawStrategyView(Analysis& a) {
    Strategy& s = *a.strategy;
    const Instrument* ins = md_.instrument(a.category, a.symbol);
    const int pd = ins ? decimalsOf(ins->tickSizeStr) : 2;

    ImGui::PushFont(fonts_.bold, ImGui::GetFontSize() * 1.1f);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(kClaudeColor));
    ImGui::TextWrapped("%s", s.name.c_str());
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::TextWrapped("%s", s.summary.c_str());

    bool onThisChart = a.symbol == md_.symbol() && a.timeframe == md_.timeframe().label && a.category == md_.category();
    ImGui::Checkbox("Show on chart", &a.showOnChart);
    if (!onThisChart) {
        ImGui::SameLine();
        ImGui::TextDisabled("(drawn on %s %s - open that chart)", a.symbol.c_str(), a.timeframe.c_str());
    }
    if (!s.indicators.empty()) {
        std::string label = "Add " + std::to_string(s.indicators.size()) + " suggested indicator" +
                            (s.indicators.size() > 1 ? "s" : "");
        if (ImGui::Button(label.c_str())) {
            static const uint32_t palette[] = {ind::rgba(255, 183, 77), ind::rgba(100, 181, 246), ind::rgba(240, 98, 146),
                                               ind::rgba(77, 208, 225), ind::rgba(174, 213, 129)};
            int added = 0;
            for (const auto& sug : s.indicators) {
                const ind::IndicatorDef* def = ind::find(sug.id);
                if (!def) continue;
                ind::Instance inst = ind::makeInstance(*def, cfg_.chart.nextUid, palette[cfg_.chart.nextUid % 5]);
                for (size_t i = 0; i < sug.params.size() && i < inst.params.size(); ++i)
                    inst.params[i] = std::clamp(sug.params[i], def->params[i].min, def->params[i].max);
                bool dup = std::any_of(cfg_.chart.indicators.begin(), cfg_.chart.indicators.end(),
                                       [&](const ind::Instance& x) { return x.id == inst.id && x.params == inst.params; });
                if (dup) continue;
                ++cfg_.chart.nextUid;
                cfg_.chart.indicators.push_back(inst);
                ++added;
            }
            a.notice = added ? "Added " + std::to_string(added) + " indicator(s) to the chart." : "Already on the chart.";
        }
        if (ImGui::IsItemHovered()) {
            std::string tip;
            for (const auto& sug : s.indicators) {
                tip += sug.id;
                for (size_t i = 0; i < sug.params.size(); ++i) tip += (i ? ", " : " ") + fmt(sug.params[i], 2);
                tip += "\n";
            }
            ImGui::SetTooltip("%s", tip.c_str());
        }
        ImGui::SameLine();
    }
    if (ImGui::Button("Use as autopilot strategy")) {
        cfg_.claude.extraInstructions = strategyAsNotes(s);
        a.notice = "Copied the rules to Autopilot > strategy notes. The risk limits still apply.";
    }
    if (!a.notice.empty()) ImGui::TextColored(theme::v4(theme::kUp), "%s", a.notice.c_str());

    ImGui::SeparatorText("What the data says now");
    ImGui::TextWrapped("%s", s.marketRead.c_str());

    ImGui::SeparatorText("Rules");
    for (size_t i = 0; i < s.rules.size(); ++i) {
        ImGui::Text("%zu.", i + 1);
        ImGui::SameLine();
        ImGui::TextWrapped("%s", s.rules[i].c_str());
    }

    ImGui::SeparatorText("Examples on the chart");
    if (!a.verified) {
        ImGui::TextDisabled("Open %s %s to check the examples against the candles.", a.symbol.c_str(), a.timeframe.c_str());
        return;
    }
    ExampleStats st = exampleStats(s);
    ImGui::TextWrapped("Checked against the real candles: %d hit target, %d hit stop, %d still open%s. Net %+.1fR.",
                       st.wins, st.losses, st.open,
                       st.invalid ? (", " + std::to_string(st.invalid) + " failed the check").c_str() : "", st.totalR);
    ImGui::TextDisabled("A few hand-picked examples are not a backtest. Click one to jump to it.");
    for (size_t i = 0; i < s.examples.size(); ++i) {
        StrategyExample& e = s.examples[i];
        ImGui::PushID(static_cast<int>(i));
        ImU32 col = !e.entryFound || !e.stopsValid || !e.entryTraded ? theme::kWarn
                    : e.result > 0                                    ? theme::kUp
                    : e.result < 0                                    ? theme::kDown
                                                                      : theme::kText;
        std::string when = e.entryTime > 0 ? fmtTime(e.entryTime, cfg_.chart.localTime) : e.entryTimeText;
        std::string row = "#" + std::to_string(i + 1) + "  " + (e.isLong ? "LONG " : "SHORT ") + when + "  @ " +
                          fmt(e.entry, pd);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(col));
        bool clicked = ImGui::Selectable(row.c_str(), a.highlight == static_cast<int>(i));
        ImGui::PopStyleColor();
        if (clicked) {
            a.highlight = static_cast<int>(i);
            a.showOnChart = true;
            if (onThisChart && e.entryFound) {
                double end = e.result != 0 ? e.resultTime : nowSeconds();
                chart_.focusTime(e.entryTime, end);
            }
        }
        if (ImGui::IsItemHovered() && !e.note.empty()) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(460);
            ImGui::TextUnformatted(e.note.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        ImGui::Indent(18);
        ImGui::TextDisabled("stop %s  target %s", fmt(e.stopLoss, pd).c_str(), fmt(e.takeProfit, pd).c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(col));
        ImGui::TextWrapped("%s", e.check.c_str());
        ImGui::PopStyleColor();
        ImGui::Unindent(18);
        ImGui::PopID();
    }

    ImGui::SeparatorText("Right now");
    if (s.setup.bias == "long" || s.setup.bias == "short") {
        ImGui::TextColored(theme::v4(s.setup.bias == "long" ? theme::kUp : theme::kDown), "%s setup",
                           s.setup.bias == "long" ? "LONG" : "SHORT");
        ImGui::SameLine();
        ImGui::TextDisabled("entry %s  stop %s  target %s", fmt(s.setup.entry, pd).c_str(),
                            fmt(s.setup.stopLoss, pd).c_str(), fmt(s.setup.takeProfit, pd).c_str());
    } else {
        ImGui::TextDisabled("No trade right now.");
    }
    ImGui::TextWrapped("%s", s.setup.trigger.c_str());

    if (!s.levels.empty()) {
        ImGui::SeparatorText("Key levels");
        for (const auto& l : s.levels) {
            ImGui::TextColored(theme::v4(kClaudeColor), "%s", fmt(l.price, pd).c_str());
            ImGui::SameLine();
            ImGui::TextWrapped("%s", l.label.c_str());
        }
    }
    if (!s.risks.empty()) {
        ImGui::SeparatorText("Risks");
        for (const auto& r : s.risks) {
            ImGui::Bullet();
            ImGui::TextWrapped("%s", r.c_str());
        }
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
                                            "Optional: a question, or the kind of strategy you want");
    }
    if (md_.category() == Category::Linear) ImGui::Checkbox("Include my account and position", &includeAccount_);
    if (analyst_.busy()) {
        ImGui::Text("%s is working on %s %s %s... %.0f s", aiName(cfg_).c_str(), pendingStrategy_ ? "a strategy for" : "an analysis of",
                    pendingSymbol_.c_str(), pendingTf_.c_str(), analyst_.elapsed());
        ImGui::SameLine();
        if (ImGui::SmallButton("Cancel")) analyst_.cancel();
    } else {
        float w = ImGui::GetContentRegionAvail().x;
        if (ImGui::Button("Analyze chart", ImVec2(w * 0.42f, 0))) startAnalysis();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Trend, levels, momentum and scenarios for this chart");
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(IM_COL32(88, 60, 140, 255)));
        if (ImGui::Button("Suggest strategy + examples", ImVec2(-1, 0))) startStrategy();
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The AI designs rules for this market and draws past examples on the chart.\n"
                              "Sends candles, indicators, order book, recent trades and your position.");
    }

    if (analyses_.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped(
            "The AI receives the recent candles (%d for an analysis, 300 for a strategy), key indicator values, "
            "your chart's indicators, the live order book, recent trades, funding and, if ticked, your position.\n\n"
            "Strategy: the AI proposes rules that fit this market and marks a few past trades on the chart. "
            "Candlewick re-checks each example against the real candles and shows what actually happened.\n\n"
            "Results are also saved to %s/analyses.md.",
            cfg_.claude.candlesInPrompt, dataDir().c_str());
        return;
    }
    ImGui::Separator();
    analysisShown_ = std::clamp(analysisShown_, 0, static_cast<int>(analyses_.size()) - 1);
    auto title = [](const Analysis& a) {
        return std::string(a.isStrategy ? "Strategy  " : "Analysis  ") + a.symbol + " " + a.timeframe + "  " +
               fmtTime(a.time, true).substr(5) + (a.error.empty() ? "" : " (failed)");
    };
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##hist", title(analyses_[static_cast<size_t>(analysisShown_)]).c_str())) {
        for (int i = static_cast<int>(analyses_.size()) - 1; i >= 0; --i) {
            if (ImGui::Selectable((title(analyses_[static_cast<size_t>(i)]) + "##" + std::to_string(i)).c_str(),
                                  i == analysisShown_))
                analysisShown_ = i;
        }
        ImGui::EndCombo();
    }
    Analysis& cur = analyses_[static_cast<size_t>(analysisShown_)];
    ImGui::TextDisabled("%.0f s%s", cur.seconds, cur.cost > 0 ? ("   cost $" + fmt(cur.cost, 4)).c_str() : "");
    if (!cur.question.empty()) ImGui::TextWrapped("You asked: %s", cur.question.c_str());
    ImGui::BeginChild("##analysis", ImVec2(0, 0), ImGuiChildFlags_Borders);
    if (!cur.error.empty()) ImGui::TextColored(theme::v4(theme::kDown), "%s", cur.error.c_str());
    else if (cur.isStrategy && cur.strategy) drawStrategyView(cur);
    else renderMarkdown(cur.text);
    ImGui::EndChild();
}

void App::drawAutopilotTab() {
    if (!cfg_.aiEnabled && !autopilot_.enabled()) {
        ImGui::TextWrapped("AI is turned off (Settings, AI). The autopilot asks the AI for every decision, so it is off too.");
        return;
    }
    ImGui::BeginChild("##apScroll", ImVec2(0, 0));
    const bool on = autopilot_.enabled();
    const bool live = cfg_.env == TradeEnv::Live;

    if (live) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kDown));
        ImGui::TextWrapped("LIVE account: the autopilot trades real money.");
        ImGui::PopStyleColor();
    }
    ImGui::TextWrapped(
        "Each run sends the chart to the AI, which answers with one decision (hold, open long/short, close, move "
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
                armAutopilotOpen_ = true;
            } else {
                runner_.stop("the AI autopilot took over");
                stopAuto("the AI autopilot took over");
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
    if (autopilot_.totalCost() > 0) ImGui::TextDisabled("AI usage this session: $%s", fmt(autopilot_.totalCost(), 4).c_str());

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
        ImGui::TextColored(theme::v4(theme::kWarn), "Short timeframes mean many AI calls (and fees).");

    ImGui::SeparatorText("Risk limits (enforced by Candlewick)");
    ImGui::BeginDisabled(on);
    auto& l = cfg_.autopilot.limits;
    float iw = 150;
    if (cfg_.riskSetup.on)
        ImGui::TextColored(theme::v4(theme::kWarn), "Position, leverage, loss and trade limits are set by the risk setup (%s).",
                           riskModeName(cfg_.riskSetup.mode));
    ImGui::BeginDisabled(cfg_.riskSetup.on);
    ImGui::SetNextItemWidth(iw);
    ImGui::InputDouble("Max position (USDT)", &l.maxPositionUsdt, 10, 100, "%.2f");
    ImGui::SetNextItemWidth(iw);
    ImGui::SliderInt("Max leverage", &l.maxLeverage, 1, 100, "%dx");
    ImGui::SetNextItemWidth(iw);
    ImGui::InputDouble("Max loss per trade (% equity)", &l.maxRiskPerTradePct, 0.1, 0.5, "%.2f");
    ImGui::SetNextItemWidth(iw);
    ImGui::InputDouble("Daily loss limit (%)", &l.maxDailyLossPct, 0.5, 1, "%.2f");
    ImGui::SetNextItemWidth(iw);
    ImGui::SliderInt("Max trades per day", &l.maxTradesPerDay, 1, 200);
    ImGui::EndDisabled();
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

    ImGui::SeparatorText("Your strategy notes for the AI");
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
