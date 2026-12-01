#include "auto/watchdog.hpp"

#include <algorithm>
#include <cmath>

#include "core/util.hpp"

namespace cw::autotrade {

using json = nlohmann::json;

double LiveStats::tStat() const {
    if (trades < 2) return 0;
    double mean = sumR / trades;
    double var = (sumR2 - trades * mean * mean) / (trades - 1);
    double sd = var > 0 ? std::sqrt(var) : 0;
    return sd > 1e-12 ? mean / sd * std::sqrt(static_cast<double>(trades)) : 0;
}

int streakLimit(const Expectation& e) {
    int a = e.maxLossStreak + 2;
    int b = static_cast<int>(std::ceil(e.maxLossStreak * 1.5));
    return std::max({4, a, b});
}

double drawdownLimitR(const Expectation& e) { return std::max({4.0, e.maxDrawdownR * 1.5, e.maxDrawdownR + 3.0}); }

PauseCheck recordTrade(LiveStats& s, double r, const Expectation& e) {
    ++s.trades;
    if (r > 0) {
        ++s.wins;
        s.lossStreak = 0;
    } else {
        ++s.lossStreak;
    }
    s.sumR += r;
    s.sumR2 += r * r;
    s.peakR = std::max(s.peakR, s.sumR);
    s.drawdownR = s.peakR - s.sumR;

    PauseCheck pc;
    int streak = streakLimit(e);
    double ddLimit = drawdownLimitR(e);
    if (s.lossStreak >= streak) {
        pc.pause = true;
        pc.reason = std::to_string(s.lossStreak) + " losses in a row (the backtest's worst was " +
                    std::to_string(e.maxLossStreak) + ")";
    } else if (s.drawdownR >= ddLimit) {
        pc.pause = true;
        pc.reason = "live drawdown of " + fmt(s.drawdownR, 1) + "R (the backtest's worst was " + fmt(e.maxDrawdownR, 1) + "R)";
    } else if (s.trades >= 15 && s.meanR() < 0 && s.tStat() < -1.0) {
        pc.pause = true;
        pc.reason = "losing on average over " + std::to_string(s.trades) + " live trades (" + fmt(s.meanR(), 2) +
                    "R per trade, the backtest made " + fmt(e.avgR, 2) + "R)";
    }
    return pc;
}

double drawdownScale(double ddPct, double half, double quarter, double stop) {
    if (ddPct >= stop) return 0;
    if (ddPct >= quarter) return 0.25;
    if (ddPct >= half) return 0.5;
    return 1;
}

double tradeR(bool isLong, double entry, double exit, double initialStop, double feeRate) {
    double risk = std::fabs(entry - initialStop);
    if (risk <= 0) return 0;
    double move = isLong ? exit - entry : entry - exit;
    double fees = (entry + exit) * feeRate;
    return (move - fees) / risk;
}

bool advanceShadow(ShadowTrade& t, const bt::Spec& s, bt::Evaluator& ev, double feeRate) {
    if (t.done) return true;
    // Real candles decide fills, stops and targets; the strategy's own bars
    // (candles, Heikin-Ashi or Renko bricks) decide trailing and exits.
    const auto& real = ev.real();
    const size_t nSig = ev.candles().size();
    size_t sp = 0;
    for (size_t j = 0; j < real.size(); ++j) {
        if (real[j].t <= t.lastBarTime || real[j].t <= t.entryBarTime) continue;
        const Candle& k = real[j];
        bool L = t.isLong;
        ++t.bars;
        t.lastBarTime = k.t;
        auto finish = [&](double px, const char* why) {
            t.done = true;
            t.r = tradeR(L, t.entry, px, t.initialStop, feeRate);
            t.reason = why;
        };
        if (L ? k.o <= t.stop : k.o >= t.stop) finish(k.o, "stop");
        else if (L ? k.l <= t.stop : k.h >= t.stop) finish(t.stop, "stop");
        else if (t.target > 0 && (L ? k.h >= t.target : k.l <= t.target)) finish(t.target, "target");
        if (t.done) return true;
        while (sp < nSig && ev.realIndex(sp) < j) ++sp;
        const bt::Group& ex = L ? s.exitLong : s.exitShort;
        for (; sp < nSig && ev.realIndex(sp) == j; ++sp) {  // signal bars this candle completed
            ++t.signalBars;
            double ns = bt::trailStop(s, ev, sp, L, t.entry, t.initialStop, t.stop);
            if (L ? ns < k.c : ns > k.c) t.stop = ns;
            if (!t.done && !ex.empty() && ev.check(ex, sp)) finish(k.c, "signal");
            else if (!t.done && s.maxBars > 0 && t.signalBars >= s.maxBars) finish(k.c, "time");
        }
        if (t.done) return true;
    }
    return false;
}

double exitFromFills(const std::vector<Fill>& fills, const std::string& symbol, bool wasLong, double since) {
    double qty = 0, value = 0;
    Side closing = wasLong ? Side::Sell : Side::Buy;
    for (const auto& f : fills) {
        if (f.symbol != symbol || f.side != closing || f.time + 1 < since || f.qty <= 0 || f.price <= 0) continue;
        qty += f.qty;
        value += f.qty * f.price;
    }
    return qty > 0 ? value / qty : 0;
}

json toJson(const LiveStats& s) {
    return {{"trades", s.trades}, {"wins", s.wins},   {"lossStreak", s.lossStreak}, {"sumR", s.sumR},
            {"sumR2", s.sumR2},   {"peakR", s.peakR}, {"drawdownR", s.drawdownR}};
}

LiveStats liveStatsFromJson(const json& j) {
    LiveStats s;
    if (!j.is_object()) return s;
    s.trades = j.value("trades", 0);
    s.wins = j.value("wins", 0);
    s.lossStreak = j.value("lossStreak", 0);
    s.sumR = j.value("sumR", 0.0);
    s.sumR2 = j.value("sumR2", 0.0);
    s.peakR = j.value("peakR", 0.0);
    s.drawdownR = j.value("drawdownR", 0.0);
    return s;
}

json toJson(const ShadowTrade& t) {
    return {{"isLong", t.isLong}, {"entry", t.entry},   {"stop", t.stop},
            {"initialStop", t.initialStop}, {"target", t.target}, {"entryBarTime", t.entryBarTime},
            {"lastBarTime", t.lastBarTime}, {"bars", t.bars},     {"signalBars", t.signalBars}, {"factor", t.factor},
            {"done", t.done},     {"r", t.r},           {"reason", t.reason}};
}

ShadowTrade shadowFromJson(const json& j) {
    ShadowTrade t;
    if (!j.is_object()) return t;
    t.isLong = j.value("isLong", true);
    t.entry = j.value("entry", 0.0);
    t.stop = j.value("stop", 0.0);
    t.initialStop = j.value("initialStop", 0.0);
    t.target = j.value("target", 0.0);
    t.entryBarTime = j.value("entryBarTime", 0.0);
    t.lastBarTime = j.value("lastBarTime", 0.0);
    t.bars = j.value("bars", 0);
    t.signalBars = j.value("signalBars", t.bars);
    t.factor = j.value("factor", 1.0);
    t.done = j.value("done", false);
    t.r = j.value("r", 0.0);
    t.reason = j.value("reason", std::string());
    return t;
}

}  // namespace cw::autotrade
