// Saving a Strategy Lab result, so an app can show it again after a restart.
#include <cmath>

#include "backtest/lab.hpp"

namespace cw::bt {

namespace {

using nlohmann::json;

double cents(double v) { return std::isfinite(v) ? std::round(v * 100) / 100 : 0.0; }

json statsToJson(const Stats& s) {
    return {s.trades, s.wins, s.winRate, s.netPct, s.profitFactor, s.maxDrawdownPct, s.avgR, s.tStat, s.score};
}

Stats statsFromJson(const json& j) {
    Stats s;
    if (!j.is_array() || j.size() < 9) return s;
    s.trades = j[0].get<int>();
    s.wins = j[1].get<int>();
    s.winRate = j[2].get<double>();
    s.netPct = j[3].get<double>();
    s.profitFactor = j[4].get<double>();
    s.maxDrawdownPct = j[5].get<double>();
    s.avgR = j[6].get<double>();
    s.tStat = j[7].get<double>();
    s.score = j[8].get<double>();
    return s;
}

json sourceToJson(const BarSource& s) { return {static_cast<int>(s.kind), s.renkoBox, s.barVolume, s.pulseUnit}; }

BarSource sourceFromJson(const json& j) {
    BarSource s;
    if (!j.is_array() || j.size() < 3) return s;
    s.kind = static_cast<BarSource::Kind>(std::clamp(j[0].get<int>(), 0, static_cast<int>(BarSource::Kind::Pulse)));
    s.renkoBox = j[1].get<double>();
    s.barVolume = j[2].get<double>();
    if (j.size() > 3) s.pulseUnit = j[3].get<double>();  // saved before pulse candles: 3 numbers
    return s;
}

}  // namespace

nlohmann::json labResultToJson(const LabResult& R, size_t maxEntries) {
    json candles = json::array();
    for (const auto& k : R.candles) candles.push_back({k.t, k.o, k.h, k.l, k.c, k.v, k.turnover});
    json entries = json::array();
    for (size_t i = 0; i < R.entries.size() && i < maxEntries; ++i) {
        const auto& e = R.entries[i];
        const Result& r = e.result;
        json trades = json::array();
        for (const auto& t : r.trades)
            trades.push_back({t.isLong, t.entryBar, t.exitBar, t.entrySignalBar, t.entryTime, t.exitTime, t.entry, t.exit,
                              t.stop, t.initialStop, t.target, t.qty, t.funding, t.pnl, t.r, t.reason});
        json equity = json::array();
        for (double v : r.equity) equity.push_back(cents(v));
        entries.push_back({{"spec", toJson(e.spec)},
                           {"round", e.round},
                           {"source", sourceToJson(e.source)},
                           {"trades", trades},
                           {"equity", equity},
                           {"split", r.splitBar},
                           {"all", statsToJson(r.all)},
                           {"train", statsToJson(r.train)},
                           {"test", statsToJson(r.test)},
                           {"foldNet", r.foldNet},
                           {"foldsPositive", r.foldsPositive},
                           {"luck", r.luckThreshold},
                           {"beatsLuck", r.beatsLuck},
                           {"robustShare", r.robustShare},
                           {"robustMedian", r.robustMedian},
                           {"robust", r.robust},
                           {"passesDev", r.passesDev},
                           {"holdoutOk", r.holdoutOk},
                           {"validated", r.validated},
                           {"verdict", r.verdict},
                           {"rankKey", r.rankKey},
                           {"maxDrawdownR", r.maxDrawdownR},
                           {"maxLossStreak", r.maxLossStreak}});
    }
    return {{"version", 1},
            {"symbol", R.symbol},
            {"timeframe", R.timeframe},
            {"category", static_cast<int>(R.category)},
            {"candles", candles},
            {"entries", entries},
            {"aiNotes", R.aiNotes},
            {"warnings", R.warnings},
            {"error", R.error},
            {"luck", R.luckThreshold},
            {"funding", R.fundingIncluded},
            {"source", sourceToJson(R.source)},
            {"signalBars", R.signalBars},
            {"buyHold", {R.buyHoldPct, R.buyHoldTrainPct, R.buyHoldTestPct}},
            {"aiCost", R.aiCost},
            {"aiTokens", R.aiTokens},
            {"library", R.libraryCount},
            {"aiCount", R.aiCount},
            {"finishedAt", R.finishedAt}};
}

std::optional<LabResult> labResultFromJson(const nlohmann::json& j, std::string* err) {
    try {
        if (!j.is_object() || j.value("version", 0) != 1) {
            if (err) *err = "unknown format";
            return std::nullopt;
        }
        LabResult R;
        R.symbol = j.value("symbol", "");
        R.timeframe = j.value("timeframe", "");
        R.category = static_cast<Category>(std::clamp(j.value("category", 1), 0, 2));
        for (const auto& k : j.at("candles")) R.candles.push_back({k[0], k[1], k[2], k[3], k[4], k[5], k[6]});
        for (const auto& e : j.at("entries")) {
            LabEntry x;
            std::string specErr;
            auto spec = parseSpec(e.at("spec"), &specErr);
            if (!spec) continue;  // a strategy the engine no longer understands
            x.spec = *spec;
            x.round = e.value("round", 0);
            x.source = sourceFromJson(e.value("source", json::array()));
            Result& r = x.result;
            for (const auto& t : e.at("trades")) {
                Trade tr;
                tr.isLong = t[0];
                tr.entryBar = t[1];
                tr.exitBar = t[2];
                tr.entrySignalBar = t[3];
                tr.entryTime = t[4];
                tr.exitTime = t[5];
                tr.entry = t[6];
                tr.exit = t[7];
                tr.stop = t[8];
                tr.initialStop = t[9];
                tr.target = t[10];
                tr.qty = t[11];
                tr.funding = t[12];
                tr.pnl = t[13];
                tr.r = t[14];
                tr.reason = t[15].get<std::string>();
                r.trades.push_back(std::move(tr));
            }
            r.equity = e.at("equity").get<std::vector<double>>();
            r.splitBar = e.value("split", static_cast<size_t>(0));
            r.all = statsFromJson(e.value("all", json::array()));
            r.train = statsFromJson(e.value("train", json::array()));
            r.test = statsFromJson(e.value("test", json::array()));
            r.foldNet = e.value("foldNet", std::vector<double>{});
            r.foldsPositive = e.value("foldsPositive", 0);
            r.luckThreshold = e.value("luck", 0.0);
            r.beatsLuck = e.value("beatsLuck", false);
            r.robustShare = e.value("robustShare", -1.0);
            r.robustMedian = e.value("robustMedian", 0.0);
            r.robust = e.value("robust", false);
            r.passesDev = e.value("passesDev", false);
            r.holdoutOk = e.value("holdoutOk", false);
            r.validated = e.value("validated", false);
            r.verdict = e.value("verdict", "");
            r.rankKey = e.value("rankKey", 0.0);
            r.maxDrawdownR = e.value("maxDrawdownR", 0.0);
            r.maxLossStreak = e.value("maxLossStreak", 0);
            R.entries.push_back(std::move(x));
        }
        R.aiNotes = j.value("aiNotes", "");
        R.warnings = j.value("warnings", std::vector<std::string>{});
        R.error = j.value("error", "");
        R.luckThreshold = j.value("luck", 0.0);
        R.fundingIncluded = j.value("funding", false);
        R.source = sourceFromJson(j.value("source", json::array()));
        R.signalBars = j.value("signalBars", static_cast<size_t>(0));
        auto bh = j.value("buyHold", std::vector<double>{});
        if (bh.size() == 3) {
            R.buyHoldPct = bh[0];
            R.buyHoldTrainPct = bh[1];
            R.buyHoldTestPct = bh[2];
        }
        R.aiCost = j.value("aiCost", 0.0);
        R.aiTokens = j.value("aiTokens", 0L);
        R.libraryCount = j.value("library", 0);
        R.aiCount = j.value("aiCount", 0);
        R.finishedAt = j.value("finishedAt", 0.0);
        return R;
    } catch (const std::exception& e) {
        if (err) *err = e.what();
        return std::nullopt;
    }
}

}  // namespace cw::bt
