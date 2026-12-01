#include "app/config.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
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
        case ChartType::Count: break;
    }
    return "?";
}

const std::vector<ChartType>& chartTypeMenu() {
    static const std::vector<ChartType> order = {
        ChartType::Candles, ChartType::HollowCandles, ChartType::VolumeCandles, ChartType::HeikinAshi,
        ChartType::Renko,   ChartType::Bars,          ChartType::Line,          ChartType::StepLine,
        ChartType::Area,    ChartType::Baseline,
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
    try {
        json j = json::parse(*text);
        c.category = static_cast<Category>(j.value("category", 1));
        c.symbol = j.value("symbol", c.symbol);
        c.tfIndex = j.value("tfIndex", c.tfIndex);
        c.env = static_cast<TradeEnv>(j.value("env", 0));
        c.paperStartBalance = j.value("paperStartBalance", c.paperStartBalance);
        c.watchlist = j.value("watchlist", c.watchlist);
        c.confirmRealOrders = j.value("confirmRealOrders", true);
        c.fontSize = j.value("fontSize", c.fontSize);
        if (j.contains("chart")) {
            const auto& ch = j["chart"];
            c.chart.type = static_cast<ChartType>(ch.value("type", 0));
            if (c.chart.type >= ChartType::Count) c.chart.type = ChartType::Candles;
            c.chart.showVolume = ch.value("showVolume", true);
            c.chart.autoScale = ch.value("autoScale", true);
            c.chart.localTime = ch.value("localTime", true);
            c.chart.showPositions = ch.value("showPositions", true);
            c.chart.showLegend = ch.value("showLegend", true);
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
        }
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
    if (any) writeFile(keysPath(), j.dump(2), true);
    else std::remove(keysPath().c_str());
}

}  // namespace cw
