#include "app/config.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <nlohmann/json.hpp>

#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

using json = nlohmann::json;

const char* chartTypeName(ChartType t) {
    switch (t) {
        case ChartType::Candles: return "Candles";
        case ChartType::HollowCandles: return "Hollow candles";
        case ChartType::HeikinAshi: return "Heikin Ashi";
        case ChartType::Bars: return "OHLC bars";
        case ChartType::Line: return "Line";
        case ChartType::StepLine: return "Step line";
        case ChartType::Area: return "Area";
        case ChartType::Baseline: return "Baseline";
        case ChartType::VolumeCandles: return "Volume candles";
        case ChartType::Renko: return "Renko";
        case ChartType::Proof: return "Proof";
        case ChartType::Pulse: return "Pulse";
        case ChartType::Tide: return "Tide";
        case ChartType::Compass: return "Compass";
        case ChartType::Odds: return "Odds";
        case ChartType::Forecast: return "Forecast";
        case ChartType::Count: break;
    }
    return "?";
}

const std::vector<ChartType>& chartTypeMenu() {
    static const std::vector<ChartType> order = {
        ChartType::Forecast,   ChartType::Odds,       ChartType::Compass, ChartType::Tide, ChartType::Pulse, ChartType::Proof,  ChartType::Candles,  ChartType::HollowCandles, ChartType::VolumeCandles,
        ChartType::HeikinAshi, ChartType::Renko, ChartType::Bars,         ChartType::Line,
        ChartType::StepLine, ChartType::Area,   ChartType::Baseline,
    };
    return order;
}

std::string envKeyName(TradeEnv e) {
    switch (e) {
        case TradeEnv::Live: return "live";
        case TradeEnv::Testnet: return "testnet";
        case TradeEnv::Demo: return "demo";
        case TradeEnv::Paper: return "paper";
    }
    return "paper";
}

const char* autoModeName(AutoMode m) {
    switch (m) {
        case AutoMode::Rules: return "Rules (copy the backtested rules, no AI)";
        case AutoMode::RulesAiCheck: return "Rules + AI check (AI reviews each signal with news)";
        case AutoMode::AiDecides: return "AI decides (AI trades each pair, guided by its rules)";
    }
    return "?";
}

double kellyFractionFor(int sizing) { return sizing >= 2 ? 1.0 : sizing == 1 ? 0.5 : 0.25; }

std::string aiName(const Config& cfg) {
    if (!cfg.useApi) return "Claude";
    return cfg.api.name.empty() ? std::string("AI") : cfg.api.name;
}

ClaudeRequest aiRequest(const Config& cfg) {
    ClaudeRequest r;
    r.timeoutSec = cfg.claude.timeoutSec;
    r.maxBudgetUsd = cfg.claude.maxBudgetUsd;
    if (cfg.useApi) {
        r.useApi = true;
        r.apiName = aiName(cfg);
        r.apiBaseUrl = trim(cfg.api.baseUrl);
        r.apiKey = cfg.aiApiKey;
        r.model = trim(cfg.api.model);
        r.jsonMode = cfg.api.jsonMode;
        r.extraBody = cfg.api.extraBody;
        r.effort = cfg.claude.effort;  // used by the Claude API
    } else {
        r.cliPath = cfg.claude.cliPath;
        r.model = cfg.claude.model;
        r.effort = cfg.claude.effort;
    }
    return r;
}

static std::string configPath() { return configDir() + "/config.json"; }
static std::string keysPath() { return configDir() + "/keys.json"; }

static std::vector<ind::Instance> defaultIndicators() {
    std::vector<ind::Instance> v;
    if (auto* d = ind::find("ema")) {
        auto a = ind::makeInstance(*d, 1, ind::rgba(255, 183, 77));
        a.params = {20};
        v.push_back(a);
        auto b = ind::makeInstance(*d, 2, ind::rgba(100, 181, 246));
        b.params = {50};
        v.push_back(b);
    }
    if (auto* d = ind::find("rsi")) v.push_back(ind::makeInstance(*d, 3, ind::rgba(179, 136, 255)));
    return v;
}

Config loadConfig() {
    Config c;
    c.chart.indicators = defaultIndicators();
    c.chart.nextUid = 4;
    auto text = readFile(configPath());
    if (!text) return c;
    std::optional<double> watchDailyLoss;
    try {
        json j = json::parse(*text);
        c.category = static_cast<Category>(j.value("category", 1));
        c.symbol = j.value("symbol", c.symbol);
        c.tfIndex = j.value("tfIndex", c.tfIndex);
        c.env = static_cast<TradeEnv>(j.value("env", 0));
        c.paperStartBalance = j.value("paperStartBalance", c.paperStartBalance);
        c.watchlist = j.value("watchlist", c.watchlist);
        c.confirmRealOrders = j.value("confirmRealOrders", true);
        c.aiEnabled = j.value("aiEnabled", true);
        c.fontSize = j.value("fontSize", c.fontSize);
        if (j.contains("chart")) {
            const auto& ch = j["chart"];
            c.chart.type = static_cast<ChartType>(std::clamp(ch.value("type", 0), 0, static_cast<int>(ChartType::Count) - 1));
            if (c.chart.type >= ChartType::Count) c.chart.type = ChartType::Candles;
            c.chart.showVolume = ch.value("showVolume", true);
            c.chart.autoScale = ch.value("autoScale", true);
            c.chart.localTime = ch.value("localTime", true);
            c.chart.showPositions = ch.value("showPositions", true);
            c.chart.showLegend = ch.value("showLegend", true);
            c.chart.showSummary = ch.value("showSummary", true);
            c.chart.showGrid = ch.value("showGrid", true);
            c.chart.showCrosshair = ch.value("showCrosshair", true);
            c.chart.showLastPrice = ch.value("showLastPrice", true);
            c.chart.showFills = ch.value("showFills", true);
            c.chart.showAiLevels = ch.value("showAiLevels", true);
            c.chart.showAiTrades = ch.value("showAiTrades", true);
            c.chart.showAiSetup = ch.value("showAiSetup", true);
            c.chart.showBacktestTrades = ch.value("showBacktestTrades", true);
            c.chart.renkoUseAtr = ch.value("renkoUseAtr", true);
            c.chart.renkoAtrLength = std::clamp(ch.value("renkoAtrLength", 14), 1, 500);
            c.chart.renkoBox = std::max(0.0, ch.value("renkoBox", 0.0));
            c.chart.volumeEqual = ch.value("volumeEqual", false);
            c.chart.volumeUseAverage = ch.value("volumeUseAverage", true);
            c.chart.volumePerCandle = std::max(0.0, ch.value("volumePerCandle", 0.0));
            c.chart.pulseSize = std::clamp(ch.value("pulseSize", 4.0), 1.0, 20.0);
            c.chart.nextUid = ch.value("nextUid", 1);
            if (ch.contains("indicators")) {
                c.chart.indicators.clear();
                for (const auto& in : ch["indicators"]) {
                    const ind::IndicatorDef* def = ind::find(in.value("id", std::string()));
                    if (!def) continue;
                    ind::Instance x = ind::makeInstance(*def, in.value("uid", c.chart.nextUid), in.value("color", 0u));
                    auto params = in.value("params", std::vector<double>());
                    for (size_t i = 0; i < params.size() && i < x.params.size(); ++i) x.params[i] = params[i];
                    x.visible = in.value("visible", true);
                    c.chart.nextUid = std::max(c.chart.nextUid, x.uid + 1);
                    c.chart.indicators.push_back(x);
                }
            }
        }
        c.useApi = j.value("useApi", false);
        if (j.contains("api")) {
            const auto& a = j["api"];
            c.api.name = a.value("name", c.api.name);
            c.api.baseUrl = a.value("baseUrl", c.api.baseUrl);
            c.api.model = a.value("model", c.api.model);
            c.api.jsonMode = std::clamp(a.value("jsonMode", 1), 0, 2);
            c.api.extraBody = a.value("extraBody", std::string());
        }
        if (j.contains("claude")) {
            const auto& cl = j["claude"];
            c.claude.cliPath = cl.value("cliPath", c.claude.cliPath);
            c.claude.model = cl.value("model", c.claude.model);
            c.claude.effort = cl.value("effort", c.claude.effort);
            c.claude.candlesInPrompt = cl.value("candlesInPrompt", c.claude.candlesInPrompt);
            c.claude.timeoutSec = cl.value("timeoutSec", c.claude.timeoutSec);
            c.claude.maxBudgetUsd = cl.value("maxBudgetUsd", c.claude.maxBudgetUsd);
            c.claude.extraInstructions = cl.value("extraInstructions", std::string());
        }
        if (j.contains("autoTrade")) {
            const auto& a = j["autoTrade"];
            auto& t = c.autoTrade;
            t.mode = static_cast<AutoMode>(std::clamp(a.value("mode", 0), 0, 2));
            t.tfIndex = std::clamp(a.value("tfIndex", 5), 3, 10);
            t.bars = std::clamp(a.value("bars", 4000), 500, 20000);
            t.universe = std::clamp(a.value("universe", 20), 1, 100);
            t.minTurnoverMillions = std::max(0.0, a.value("minTurnoverMillions", 50.0));
            t.symbols = a.value("symbols", std::string());
            t.pairs = std::clamp(a.value("pairs", 3), 1, 20);
            t.aiInScan = a.value("aiInScan", true);
            t.useNews = a.value("useNews", true);
            t.cryptoOnly = a.value("cryptoOnly", true);
            t.rescanHours = std::clamp(a.value("rescanHours", 24.0), 1.0, 24.0 * 30);
            t.sizing = std::clamp(a.value("sizing", 0), 0, 2);
            t.maxTotalRiskPct = std::clamp(a.value("maxTotalRiskPct", 3.0), 0.1, 100.0);
            t.maxPositionPctEquity = std::clamp(a.value("maxPositionPctEquity", 200.0), 1.0, 5000.0);
            t.maxSameSideRiskPct = std::clamp(a.value("maxSameSideRiskPct", 2.0), 0.1, 100.0);
            t.capsOn = a.value("capsOn", true);
            t.ddHalfPct = std::clamp(a.value("ddHalfPct", 5.0), 0.5, 90.0);
            t.ddQuarterPct = std::clamp(a.value("ddQuarterPct", 10.0), t.ddHalfPct, 95.0);
            t.ddStopPct = std::clamp(a.value("ddStopPct", 20.0), t.ddQuarterPct, 99.0);
            t.watchdog = a.value("watchdog", true);
            // Settings from before 0.21.0 have only the switch "Trend rules only": off stays every
            // strategy; on (the default, also before 0.20.0) becomes the one rule on every coin, except
            // that a trader left running keeps the trend rules it was started with.
            const bt::ScanRules before = !a.value("trendOnly", true)                      ? bt::ScanRules::All
                                         : std::ifstream(dataDir() + "/keep_running.json") ? bt::ScanRules::Trend
                                                                                           : bt::ScanRules::EveryCoin;
            t.rules = bt::scanRulesFrom(a.value("scanRules", std::string()), before);
            t.allTimeframes = a.value("allTimeframes", true);
            t.tailorPairs = std::clamp(a.value("tailorPairs", 6), 0, 20);
            t.fillUniverse = a.value("fillUniverse", true);
            t.searchHeikinAshi = a.value("searchHeikinAshi", true);
            t.searchRenko = a.value("searchRenko", true);
            t.searchVolume = a.value("searchVolume", true);
            t.searchPulse = a.value("searchPulse", true);
            t.searchCompass = a.value("searchCompass", true);
            t.searchTide = a.value("searchTide", true);
            t.searchProof = a.value("searchProof", true);
            t.searchOdds = a.value("searchOdds", true);
            t.scanPairs = a.value("scanPairs", true);
            if (a.contains("watch") && a["watch"].is_object()) {
                const auto& w = a["watch"];
                t.watch.on = w.value("on", false);
                t.watch.count = std::clamp(w.value("count", 10), 1, 50);
                t.watch.list = w.value("list", std::string());
                t.watch.tfIndex = std::clamp(w.value("tfIndex", 5), 3, 7);
                t.watch.maxTrades = std::clamp(w.value("maxTrades", 3), 1, 20);
                t.watch.riskPct = std::clamp(w.value("riskPct", 0.5), 0.05, 100.0);
                t.watch.maxLeverage = std::clamp(w.value("maxLeverage", 10), 1, 100);
                t.watch.joinOpen = w.value("joinOpen", true);
                t.watch.capsOn = w.value("capsOn", true);
                t.watch.stopMoves = std::clamp(w.value("stopMoves", 0.75), 0.75, 1.5);
                t.watch.pauseHours = std::clamp(w.value("pauseHours", 48.0), 0.0, 168.0);
                // Before the Odds trader had its own caps it used the Auto Trader's.
                t.watch.maxTotalRiskPct = std::clamp(w.value("maxTotalRiskPct", t.maxTotalRiskPct), 0.1, 100.0);
                t.watch.maxSideRiskPct = std::clamp(w.value("maxSideRiskPct", t.maxSameSideRiskPct), 0.1, 100.0);
                if (w.contains("dailyLossPct") && w["dailyLossPct"].is_number()) watchDailyLoss = w["dailyLossPct"].get<double>();
            }
            if (a.contains("gainers") && a["gainers"].is_object()) {
                const auto& w = a["gainers"];
                auto& g = t.gainers;
                const OddsWatchSettings d = gainersDefaults();
                g.on = w.value("on", false);
                g.count = std::clamp(w.value("count", d.count), 1, 100);
                g.list = w.value("list", std::string());
                g.tfIndex = 5;  // it reads 1h bars
                g.maxTrades = std::clamp(w.value("maxTrades", d.maxTrades), 1, 20);
                g.riskPct = std::clamp(w.value("riskPct", d.riskPct), 0.05, 100.0);
                g.maxLeverage = std::clamp(w.value("maxLeverage", d.maxLeverage), 1, 100);
                g.joinOpen = false;
                g.capsOn = w.value("capsOn", true);
                g.maxTotalRiskPct = std::clamp(w.value("maxTotalRiskPct", d.maxTotalRiskPct), 0.1, 100.0);
                g.maxSideRiskPct = std::clamp(w.value("maxSideRiskPct", d.maxSideRiskPct), 0.1, 100.0);
                g.dailyLossPct = std::clamp(w.value("dailyLossPct", d.dailyLossPct), 0.1, 100.0);
                g.stopMoves = std::clamp(w.value("stopMoves", d.stopMoves), 0.5, 2.0);
                g.pauseHours = std::clamp(w.value("pauseHours", d.pauseHours), 0.0, 168.0);
                g.minChance = std::clamp(w.value("minChance", d.minChance), 0.05, 0.40);
                g.trailMoves = std::clamp(w.value("trailMoves", d.trailMoves), 0.0, 3.0);
                g.holdHours = std::clamp(w.value("holdHours", d.holdHours), 1, 168);
            }
        }
        if (j.contains("riskSetup") && j["riskSetup"].is_object()) {
            const auto& r = j["riskSetup"];
            auto& R = c.riskSetup;
            R.on = r.value("on", false);
            R.mode = static_cast<RiskMode>(std::clamp(r.value("mode", 1), 0, 3));
            R.useAi = r.value("useAi", true);
            R.retuneMovePct = std::clamp(r.value("retuneMovePct", 20.0), 5.0, 90.0);
            R.retuneHours = std::clamp(r.value("retuneHours", 24.0), 1.0, 720.0);
            R.lastAt = r.value("lastAt", 0.0);
            R.lastEquity = r.value("lastEquity", 0.0);
            R.lastEnv = r.value("lastEnv", -1);
            R.lastMode = r.value("lastMode", -1);
            R.lastBy = r.value("lastBy", std::string());
            R.lastReason = r.value("lastReason", std::string());
            if (r.contains("lastChanges") && r["lastChanges"].is_array())
                for (const auto& x : r["lastChanges"])
                    if (x.is_string()) R.lastChanges.push_back(x.get<std::string>());
        }
        if (j.contains("echo") && j["echo"].is_object()) {
            const auto& e = j["echo"];
            auto& E = c.echo;
            const EchoSettings d;
            E.on = e.value("on", false);
            E.budget = std::clamp(e.value("budget", d.budget), 10.0, 1e9);
            E.targetVol = std::clamp(e.value("targetVol", d.targetVol), 0.1, 2.0);
            E.topN = std::clamp(e.value("topN", d.topN), 1, 30);
            E.maxGross = std::clamp(e.value("maxGross", d.maxGross), 0.5, 10.0);
            E.leverage = std::clamp(e.value("leverage", d.leverage), 1, 50);
            E.band = std::clamp(e.value("band", d.band), 0.0, 0.5);
            E.minOrder = std::clamp(e.value("minOrder", d.minOrder), 1.0, 1000.0);
            E.maxLotPct = std::clamp(e.value("maxLotPct", d.maxLotPct), 0.01, 1.0);
            E.minDollarVolM = std::clamp(e.value("minDollarVolM", d.minDollarVolM), 0.0, 10000.0);
            E.rebalanceMinute = std::clamp(e.value("rebalanceMinute", d.rebalanceMinute), 1, 600);
            // Added in 0.21.0: a trader that was already running keeps what it trades until it is turned on.
            E.flow = e.value("flow", !E.on);
            E.lockShare = std::clamp(e.value("lockShare", d.lockShare), 0.0, 1.0);
            E.lockToFunding = e.value("lockToFunding", d.lockToFunding);
        }
        if (j.contains("alerts")) {
            const auto& al = j["alerts"];
            c.alerts.telegramChatId = al.value("telegramChatId", std::string());
            c.alerts.trades = al.value("trades", true);
            c.alerts.problems = al.value("problems", true);
            c.alerts.daily = al.value("daily", true);
        }
        if (j.contains("autopilot")) {
            const auto& ap = j["autopilot"];
            c.autopilot.cadence = static_cast<Cadence>(ap.value("cadence", 0));
            c.autopilot.everyMinutes = ap.value("everyMinutes", c.autopilot.everyMinutes);
            auto& l = c.autopilot.limits;
            const auto& lj = ap.value("limits", json::object());
            l.maxPositionUsdt = lj.value("maxPositionUsdt", l.maxPositionUsdt);
            l.maxLeverage = lj.value("maxLeverage", l.maxLeverage);
            l.maxRiskPerTradePct = lj.value("maxRiskPerTradePct", l.maxRiskPerTradePct);
            l.requireStopLoss = lj.value("requireStopLoss", l.requireStopLoss);
            l.minConfidence = lj.value("minConfidence", l.minConfidence);
            l.maxTradesPerDay = lj.value("maxTradesPerDay", l.maxTradesPerDay);
            l.maxDailyLossPct = lj.value("maxDailyLossPct", l.maxDailyLossPct);
            l.minRewardRisk = lj.value("minRewardRisk", l.minRewardRisk);
            l.allowShorts = lj.value("allowShorts", l.allowShorts);
            l.maxRiskPerTradePct = std::clamp(l.maxRiskPerTradePct, 0.05, 100.0);
            l.maxDailyLossPct = std::clamp(l.maxDailyLossPct, 0.1, 100.0);
        }
        c.autoTrade.watch.dailyLossPct = std::clamp(watchDailyLoss.value_or(c.autopilot.limits.maxDailyLossPct), 0.1, 100.0);
    } catch (const std::exception& e) {
        logWarn(std::string("config.json unreadable, using defaults: ") + e.what());
    }
    if (c.tfIndex < 0 || c.tfIndex >= static_cast<int>(kTimeframes.size())) c.tfIndex = 5;
    return c;
}

std::string serializeConfig(const Config& c) {
    json j;
    j["category"] = static_cast<int>(c.category);
    j["symbol"] = c.symbol;
    j["tfIndex"] = c.tfIndex;
    j["env"] = static_cast<int>(c.env);
    j["paperStartBalance"] = c.paperStartBalance;
    j["watchlist"] = c.watchlist;
    j["confirmRealOrders"] = c.confirmRealOrders;
    j["aiEnabled"] = c.aiEnabled;
    j["fontSize"] = c.fontSize;
    json inds = json::array();
    for (const auto& in : c.chart.indicators)
        inds.push_back({{"uid", in.uid}, {"id", in.id}, {"params", in.params}, {"color", in.color}, {"visible", in.visible}});
    j["chart"] = {{"type", static_cast<int>(c.chart.type)},
                  {"showVolume", c.chart.showVolume},
                  {"autoScale", c.chart.autoScale},
                  {"localTime", c.chart.localTime},
                  {"showPositions", c.chart.showPositions},
                  {"showLegend", c.chart.showLegend},
                  {"showSummary", c.chart.showSummary},
                  {"showGrid", c.chart.showGrid},
                  {"showCrosshair", c.chart.showCrosshair},
                  {"showLastPrice", c.chart.showLastPrice},
                  {"showFills", c.chart.showFills},
                  {"showAiLevels", c.chart.showAiLevels},
                  {"showAiTrades", c.chart.showAiTrades},
                  {"showAiSetup", c.chart.showAiSetup},
                  {"showBacktestTrades", c.chart.showBacktestTrades},
                  {"renkoUseAtr", c.chart.renkoUseAtr},
                  {"renkoAtrLength", c.chart.renkoAtrLength},
                  {"renkoBox", c.chart.renkoBox},
                  {"volumeEqual", c.chart.volumeEqual},
                  {"volumeUseAverage", c.chart.volumeUseAverage},
                  {"volumePerCandle", c.chart.volumePerCandle},
                  {"pulseSize", c.chart.pulseSize},
                  {"nextUid", c.chart.nextUid},
                  {"indicators", inds}};
    j["useApi"] = c.useApi;
    j["api"] = {{"name", c.api.name},
                {"baseUrl", c.api.baseUrl},
                {"model", c.api.model},
                {"jsonMode", c.api.jsonMode},
                {"extraBody", c.api.extraBody}};
    j["claude"] = {{"cliPath", c.claude.cliPath},
                   {"model", c.claude.model},
                   {"effort", c.claude.effort},
                   {"candlesInPrompt", c.claude.candlesInPrompt},
                   {"timeoutSec", c.claude.timeoutSec},
                   {"maxBudgetUsd", c.claude.maxBudgetUsd},
                   {"extraInstructions", c.claude.extraInstructions}};
    const auto& t = c.autoTrade;
    j["autoTrade"] = {{"mode", static_cast<int>(t.mode)},
                      {"tfIndex", t.tfIndex},
                      {"bars", t.bars},
                      {"universe", t.universe},
                      {"minTurnoverMillions", t.minTurnoverMillions},
                      {"symbols", t.symbols},
                      {"pairs", t.pairs},
                      {"aiInScan", t.aiInScan},
                      {"useNews", t.useNews},
                      {"cryptoOnly", t.cryptoOnly},
                      {"rescanHours", t.rescanHours},
                      {"sizing", t.sizing},
                      {"maxTotalRiskPct", t.maxTotalRiskPct},
                      {"maxPositionPctEquity", t.maxPositionPctEquity},
                      {"maxSameSideRiskPct", t.maxSameSideRiskPct},
                      {"ddHalfPct", t.ddHalfPct},
                      {"ddQuarterPct", t.ddQuarterPct},
                      {"ddStopPct", t.ddStopPct},
                      {"watchdog", t.watchdog},
                      {"scanRules", bt::scanRulesId(t.rules)},
                      {"trendOnly", t.rules != bt::ScanRules::All},  // read by versions before 0.21.0
                      {"allTimeframes", t.allTimeframes},
                      {"tailorPairs", t.tailorPairs},
                      {"fillUniverse", t.fillUniverse},
                      {"searchHeikinAshi", t.searchHeikinAshi},
                      {"searchRenko", t.searchRenko},
                      {"searchVolume", t.searchVolume},
                      {"searchPulse", t.searchPulse},
                      {"searchCompass", t.searchCompass},
                      {"searchTide", t.searchTide},
                      {"searchProof", t.searchProof},
                      {"searchOdds", t.searchOdds},
                      {"scanPairs", t.scanPairs},
                      {"capsOn", t.capsOn},
                      {"watch",
                       {{"on", t.watch.on},
                        {"count", t.watch.count},
                        {"list", t.watch.list},
                        {"tfIndex", t.watch.tfIndex},
                        {"maxTrades", t.watch.maxTrades},
                        {"riskPct", t.watch.riskPct},
                        {"maxLeverage", t.watch.maxLeverage},
                        {"joinOpen", t.watch.joinOpen},
                        {"capsOn", t.watch.capsOn},
                        {"maxTotalRiskPct", t.watch.maxTotalRiskPct},
                        {"maxSideRiskPct", t.watch.maxSideRiskPct},
                        {"dailyLossPct", t.watch.dailyLossPct},
                        {"stopMoves", t.watch.stopMoves},
                        {"pauseHours", t.watch.pauseHours}}},
                      {"gainers",
                       {{"on", t.gainers.on},
                        {"count", t.gainers.count},
                        {"list", t.gainers.list},
                        {"maxTrades", t.gainers.maxTrades},
                        {"riskPct", t.gainers.riskPct},
                        {"maxLeverage", t.gainers.maxLeverage},
                        {"capsOn", t.gainers.capsOn},
                        {"maxTotalRiskPct", t.gainers.maxTotalRiskPct},
                        {"maxSideRiskPct", t.gainers.maxSideRiskPct},
                        {"dailyLossPct", t.gainers.dailyLossPct},
                        {"stopMoves", t.gainers.stopMoves},
                        {"pauseHours", t.gainers.pauseHours},
                        {"minChance", t.gainers.minChance},
                        {"trailMoves", t.gainers.trailMoves},
                        {"holdHours", t.gainers.holdHours}}}};
    const auto& R = c.riskSetup;
    j["riskSetup"] = {{"on", R.on},
                      {"mode", static_cast<int>(R.mode)},
                      {"useAi", R.useAi},
                      {"retuneMovePct", R.retuneMovePct},
                      {"retuneHours", R.retuneHours},
                      {"lastAt", R.lastAt},
                      {"lastEquity", R.lastEquity},
                      {"lastEnv", R.lastEnv},
                      {"lastMode", R.lastMode},
                      {"lastBy", R.lastBy},
                      {"lastReason", R.lastReason},
                      {"lastChanges", R.lastChanges}};
    const auto& E = c.echo;
    j["echo"] = {{"on", E.on},
                 {"budget", E.budget},
                 {"targetVol", E.targetVol},
                 {"topN", E.topN},
                 {"maxGross", E.maxGross},
                 {"leverage", E.leverage},
                 {"band", E.band},
                 {"minOrder", E.minOrder},
                 {"maxLotPct", E.maxLotPct},
                 {"minDollarVolM", E.minDollarVolM},
                 {"rebalanceMinute", E.rebalanceMinute},
                 {"flow", E.flow},
                 {"lockShare", E.lockShare},
                 {"lockToFunding", E.lockToFunding}};
    j["alerts"] = {{"telegramChatId", c.alerts.telegramChatId},
                   {"trades", c.alerts.trades},
                   {"problems", c.alerts.problems},
                   {"daily", c.alerts.daily}};
    const auto& l = c.autopilot.limits;
    j["autopilot"] = {{"cadence", static_cast<int>(c.autopilot.cadence)},
                      {"everyMinutes", c.autopilot.everyMinutes},
                      {"limits",
                       {{"maxPositionUsdt", l.maxPositionUsdt},
                        {"maxLeverage", l.maxLeverage},
                        {"maxRiskPerTradePct", l.maxRiskPerTradePct},
                        {"requireStopLoss", l.requireStopLoss},
                        {"minConfidence", l.minConfidence},
                        {"maxTradesPerDay", l.maxTradesPerDay},
                        {"maxDailyLossPct", l.maxDailyLossPct},
                        {"minRewardRisk", l.minRewardRisk},
                        {"allowShorts", l.allowShorts}}}};
    return j.dump(2);
}

void saveConfig(const Config& c) { writeFile(configPath(), serializeConfig(c), true); }

KeyStore loadKeys() {
    KeyStore ks;
    if (auto text = readFile(keysPath())) {
        try {
            json j = json::parse(*text);
            for (TradeEnv e : {TradeEnv::Live, TradeEnv::Testnet, TradeEnv::Demo}) {
                std::string n = envKeyName(e);
                if (j.contains(n)) ks.keys[e] = {j[n].value("key", ""), j[n].value("secret", "")};
            }
            if (j.contains("ai")) ks.aiKey = j["ai"].value("key", "");
            if (j.contains("telegram")) ks.telegramToken = j["telegram"].value("token", "");
        } catch (...) {
            logWarn("keys.json unreadable - ignoring stored keys");
        }
    }
    for (TradeEnv e : {TradeEnv::Live, TradeEnv::Testnet, TradeEnv::Demo}) {
        std::string up = toUpper(envKeyName(e));
        const char* k = std::getenv(("CANDLEWICK_" + up + "_API_KEY").c_str());
        const char* s = std::getenv(("CANDLEWICK_" + up + "_API_SECRET").c_str());
        if (k && s && *k && *s) {
            ks.keys[e] = {k, s};
            ks.fromEnvironment[e] = true;
        }
    }
    for (const char* var : {"CANDLEWICK_AI_API_KEY", "DASHSCOPE_API_KEY"}) {
        const char* v = std::getenv(var);
        if (v && *v) {
            ks.aiKey = v;
            ks.aiKeyFromEnvironment = true;
            break;
        }
    }
    if (const char* v = std::getenv("CANDLEWICK_TELEGRAM_TOKEN"); v && *v) {
        ks.telegramToken = v;
        ks.telegramFromEnvironment = true;
    }
    return ks;
}

void saveKeys(const KeyStore& ks, const std::map<TradeEnv, bool>& persist) {
    json j = json::object();
    bool any = false;
    for (const auto& [e, k] : ks.keys) {
        auto it = persist.find(e);
        if (it == persist.end() || !it->second || !k.valid()) continue;
        if (ks.fromEnvironment.count(e) && ks.fromEnvironment.at(e)) continue;  // never copy env secrets to disk
        j[envKeyName(e)] = {{"key", k.key}, {"secret", k.secret}};
        any = true;
    }
    if (ks.rememberAiKey && !ks.aiKeyFromEnvironment && !ks.aiKey.empty()) {
        j["ai"] = {{"key", ks.aiKey}};
        any = true;
    }
    if (!ks.telegramFromEnvironment && !ks.telegramToken.empty()) {
        j["telegram"] = {{"token", ks.telegramToken}};
        any = true;
    }
    if (any) writeFile(keysPath(), j.dump(2), true);
    else std::remove(keysPath().c_str());
}

}  // namespace cw
