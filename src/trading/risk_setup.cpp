#include "trading/risk_setup.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "core/util.hpp"

namespace cw {

using json = nlohmann::json;

const char* riskModeKey(RiskMode m) {
    switch (m) {
        case RiskMode::Conservative: return "conservative";
        case RiskMode::Balanced: return "balanced";
        case RiskMode::Aggressive: return "aggressive";
        case RiskMode::Gambler: return "gambler";
    }
    return "balanced";
}

const char* riskModeName(RiskMode m) {
    switch (m) {
        case RiskMode::Conservative: return "Conservative";
        case RiskMode::Balanced: return "Balanced";
        case RiskMode::Aggressive: return "Aggressive";
        case RiskMode::Gambler: return "Gambler";
    }
    return "Balanced";
}

std::optional<RiskMode> riskModeFrom(const std::string& key) {
    for (RiskMode m : {RiskMode::Conservative, RiskMode::Balanced, RiskMode::Aggressive, RiskMode::Gambler})
        if (key == riskModeKey(m) || key == riskModeName(m)) return m;
    return std::nullopt;
}

std::string riskModeBlurb(RiskMode m) {
    switch (m) {
        case RiskMode::Conservative:
            return "Small risks, few trades and low leverage: slow, and a bad week costs little.";
        case RiskMode::Balanced:
            return "About 0.75% of the balance per trade, a few trades at once, moderate leverage.";
        case RiskMode::Aggressive:
            return "1-3% per trade, more trades and high leverage: large swings, a losing run hurts.";
        case RiskMode::Gambler:
            return "5-20% per trade and up to 100x: a few losses in a row can take most of the balance.";
    }
    return "";
}

const std::vector<RiskField>& riskFields() {
    static const std::vector<RiskField> f = {
        {"riskPerTradePct", "Auto: risk per trade", &RiskPlan::riskPerTradePct, false, "%"},
        {"sizing", "Auto: sizing (picked pairs)", &RiskPlan::sizing, true, ""},
        {"pairs", "Auto: pairs at once (picked pairs)", &RiskPlan::pairs, true, ""},
        {"maxLeverage", "Auto: max leverage", &RiskPlan::maxLeverage, true, "x"},
        {"maxTotalRiskPct", "Auto: open risk cap", &RiskPlan::maxTotalRiskPct, false, "%"},
        {"maxSideRiskPct", "Auto: one-side risk cap", &RiskPlan::maxSideRiskPct, false, "%"},
        {"maxPositionPctEquity", "Auto: largest position (% of balance)", &RiskPlan::maxPositionPctEquity, false, "%"},
        {"dailyLossPct", "Daily loss limit", &RiskPlan::dailyLossPct, false, "%"},
        {"maxTradesPerDay", "Trades per day", &RiskPlan::maxTradesPerDay, true, ""},
        {"ddHalfPct", "Halve risk after a drawdown of", &RiskPlan::ddHalfPct, false, "%"},
        {"ddQuarterPct", "Quarter risk after a drawdown of", &RiskPlan::ddQuarterPct, false, "%"},
        {"ddStopPct", "No new trades after a drawdown of", &RiskPlan::ddStopPct, false, "%"},
        {"oddsRiskPct", "Odds: risk per trade", &RiskPlan::oddsRiskPct, false, "%"},
        {"oddsMaxTrades", "Odds: trades at once", &RiskPlan::oddsMaxTrades, true, ""},
        {"oddsMaxLeverage", "Odds: max leverage", &RiskPlan::oddsMaxLeverage, true, "x"},
        {"oddsTotalRiskPct", "Odds: open risk cap", &RiskPlan::oddsTotalRiskPct, false, "%"},
        {"oddsSideRiskPct", "Odds: one-side risk cap", &RiskPlan::oddsSideRiskPct, false, "%"},
        {"oddsDailyLossPct", "Odds: daily loss limit", &RiskPlan::oddsDailyLossPct, false, "%"},
    };
    return f;
}

namespace {

RiskPlan planOf(std::initializer_list<double> v) {
    RiskPlan p;
    const auto& f = riskFields();
    size_t i = 0;
    for (double x : v) p.*(f[i++].member) = x;
    return p;
}

// Order: risk, sizing, pairs, leverage, total, side, position %, daily loss, trades/day,
// drawdown half/quarter/stop, odds risk, odds trades, odds leverage, odds total, odds side, odds daily.
const RiskBounds kConservative = {
    planOf({0.1, 0, 1, 1, 0.5, 0.3, 50, 1, 2, 2, 4, 8, 0.1, 1, 1, 0.5, 0.3, 1}),
    planOf({0.3, 0, 2, 3, 1.5, 1, 100, 2, 4, 3, 6, 10, 0.25, 2, 3, 1, 0.75, 2}),
    planOf({0.5, 0, 3, 3, 2, 1.5, 150, 3, 6, 4, 8, 12, 0.5, 3, 5, 2, 1.5, 3}),
};
const RiskBounds kBalanced = {
    planOf({0.5, 0, 2, 2, 2, 1, 100, 3, 4, 4, 8, 15, 0.25, 2, 3, 1.5, 1, 3}),
    planOf({0.75, 0, 3, 5, 3, 2, 200, 4, 8, 5, 10, 20, 0.5, 3, 10, 3, 2, 5}),
    planOf({1, 1, 5, 10, 5, 3, 300, 6, 12, 7, 14, 25, 1, 5, 10, 5, 3, 6}),
};
const RiskBounds kAggressive = {
    planOf({1, 1, 3, 5, 5, 3, 200, 6, 10, 7, 15, 25, 1, 3, 10, 5, 3, 6}),
    planOf({2, 1, 5, 20, 8, 5, 500, 10, 20, 10, 20, 35, 1.5, 5, 20, 8, 5, 10}),
    planOf({3, 1, 8, 25, 12, 8, 800, 15, 30, 15, 25, 45, 3, 8, 25, 12, 8, 15}),
};
const RiskBounds kGambler = {
    planOf({5, 2, 3, 20, 20, 10, 800, 20, 30, 15, 35, 55, 3, 4, 20, 20, 10, 20}),
    planOf({8, 2, 8, 50, 40, 25, 2000, 35, 60, 25, 45, 70, 5, 8, 50, 40, 25, 35}),
    planOf({20, 2, 12, 100, 60, 40, 2000, 50, 100, 35, 55, 90, 15, 12, 100, 60, 40, 50}),
};

std::string num(double v, int maxDecimals) {
    std::string s = fmt(v, maxDecimals);
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s;
}

std::string money(double v) {
    // 1234.5 -> "1,234.50"; large balances without cents.
    std::string s = fmt(std::fabs(v), v >= 10000 ? 0 : 2);
    size_t dot = s.find('.');
    size_t intEnd = dot == std::string::npos ? s.size() : dot;
    for (long i = static_cast<long>(intEnd) - 3; i > 0; i -= 3) s.insert(static_cast<size_t>(i), ",");
    return (v < 0 ? "-" : "") + s;
}

}  // namespace

const RiskBounds& riskBounds(RiskMode m) {
    switch (m) {
        case RiskMode::Conservative: return kConservative;
        case RiskMode::Balanced: return kBalanced;
        case RiskMode::Aggressive: return kAggressive;
        case RiskMode::Gambler: return kGambler;
    }
    return kBalanced;
}

std::string fieldValue(const RiskField& f, double v) {
    if (std::string(f.key) == "sizing") {
        int k = static_cast<int>(std::lround(v));
        return k <= 0 ? "1/4 Kelly" : k == 1 ? "1/2 Kelly" : "full Kelly";
    }
    return num(v, f.whole ? 0 : 2) + f.unit;
}

RiskPlan clampPlan(RiskPlan p, RiskMode m) {
    const auto& b = riskBounds(m);
    for (const auto& f : riskFields()) {
        double& v = p.*(f.member);
        const double lo = b.lo.*(f.member), hi = b.hi.*(f.member);
        if (!std::isfinite(v)) v = b.mid.*(f.member);
        v = std::clamp(v, lo, hi);
        v = f.whole ? std::round(v) : std::round(v * 100) / 100;
    }
    p.riskPerTradePct = std::min(p.riskPerTradePct, p.maxTotalRiskPct);
    p.maxSideRiskPct = std::min(p.maxSideRiskPct, p.maxTotalRiskPct);
    p.oddsRiskPct = std::min(p.oddsRiskPct, p.oddsTotalRiskPct);
    p.oddsSideRiskPct = std::min(p.oddsSideRiskPct, p.oddsTotalRiskPct);
    p.ddQuarterPct = std::max(p.ddQuarterPct, p.ddHalfPct);
    p.ddStopPct = std::min(99.0, std::max(p.ddStopPct, p.ddQuarterPct));
    p.maxTradesPerDay = std::min(200.0, std::max(p.maxTradesPerDay, p.pairs * 2));
    return p;
}

RiskPlan rulesPlan(RiskMode m, const RiskInputs& in) {
    const auto& b = riskBounds(m);
    RiskPlan p = b.mid;
    const double E = in.equity;
    std::vector<std::string> notes;
    if (E > 0 && E < 500) {
        // A trade must still be worth the exchange's smallest order at a typical 2% stop,
        // and fewer trades at once leave each more margin.
        const double need = std::max(1.0, in.minOrderUsdt) * 1.5 * 0.02 / E * 100.0;
        if (need > p.riskPerTradePct) p.riskPerTradePct = need;
        if (need > p.oddsRiskPct) p.oddsRiskPct = need;
        const double fit = std::max(1.0, std::floor(E / 25.0));
        p.pairs = std::min(p.pairs, fit);
        p.oddsMaxTrades = std::min(p.oddsMaxTrades, fit);
        std::string n = "The balance is small, so fewer trades run at once and each is big enough for the exchange's smallest order";
        if (need > b.hi.riskPerTradePct)
            n += "; even at this mode's most, some orders will be below the minimum and skipped (Aggressive or a bigger balance helps)";
        else
            n += "; markets with a large minimum (BTC is 0.001 BTC) may still be skipped";
        notes.push_back(n + ".");
    }
    if (E >= 50000) {
        // A large balance needs little leverage, and very large positions move thin markets.
        p.maxLeverage = std::max(b.lo.maxLeverage, std::round(b.mid.maxLeverage * 0.5));
        p.oddsMaxLeverage = std::max(b.lo.oddsMaxLeverage, std::round(b.mid.oddsMaxLeverage * 0.5));
        p.maxPositionPctEquity = std::max(b.lo.maxPositionPctEquity, b.mid.maxPositionPctEquity * 0.75);
        notes.push_back("A large balance needs less leverage, so it is lower.");
    }
    if (E >= 500000) {
        p.maxLeverage = b.lo.maxLeverage;
        p.oddsMaxLeverage = b.lo.oddsMaxLeverage;
        p.maxPositionPctEquity = b.lo.maxPositionPctEquity;
        p.pairs = b.hi.pairs;
        p.oddsMaxTrades = b.hi.oddsMaxTrades;
        notes.push_back("A very large balance is spread over more markets so no position moves a thin market.");
    }
    p = clampPlan(p, m);
    p.by = "rules";
    std::ostringstream o;
    o << riskModeName(m) << " for a " << money(E) << " USDT balance: " << num(p.riskPerTradePct, 2) << "% risk per trade (Odds "
      << num(p.oddsRiskPct, 2) << "%), ";
    if (in.everyCoin) o << "at most " << num(p.maxTotalRiskPct, 2) << "% at risk in the Auto Trader's trades together and ";
    else o << num(p.pairs, 0) << " pairs and ";
    o << num(p.oddsMaxTrades, 0) << " Odds trades at once, leverage up to " << num(p.maxLeverage, 0) << "x, daily loss limit " << num(p.dailyLossPct, 2)
      << "%.";
    for (const auto& n : notes) o << " " << n;
    p.reason = o.str();
    return p;
}

RiskPlan currentPlan(const Config& cfg) {
    const auto& a = cfg.autoTrade;
    const auto& l = cfg.autopilot.limits;
    const auto& w = a.watch;
    RiskPlan p;
    p.riskPerTradePct = l.maxRiskPerTradePct;
    p.sizing = a.sizing;
    p.pairs = a.pairs;
    p.maxLeverage = l.maxLeverage;
    p.maxTotalRiskPct = a.maxTotalRiskPct;
    p.maxSideRiskPct = a.maxSameSideRiskPct;
    p.maxPositionPctEquity = a.maxPositionPctEquity;
    p.dailyLossPct = l.maxDailyLossPct;
    p.maxTradesPerDay = l.maxTradesPerDay;
    p.ddHalfPct = a.ddHalfPct;
    p.ddQuarterPct = a.ddQuarterPct;
    p.ddStopPct = a.ddStopPct;
    p.oddsRiskPct = w.riskPct;
    p.oddsMaxTrades = w.maxTrades;
    p.oddsMaxLeverage = w.maxLeverage;
    p.oddsTotalRiskPct = w.maxTotalRiskPct;
    p.oddsSideRiskPct = w.maxSideRiskPct;
    p.oddsDailyLossPct = w.dailyLossPct;
    return p;
}

void applyPlan(const RiskPlan& p, Config& cfg, double equity) {
    auto& a = cfg.autoTrade;
    auto& l = cfg.autopilot.limits;
    auto& w = a.watch;
    auto whole = [](double v) { return static_cast<int>(std::lround(v)); };
    l.maxRiskPerTradePct = p.riskPerTradePct;
    a.sizing = std::clamp(whole(p.sizing), 0, 2);
    a.pairs = std::clamp(whole(p.pairs), 1, 20);
    l.maxLeverage = std::clamp(whole(p.maxLeverage), 1, 100);
    a.maxTotalRiskPct = p.maxTotalRiskPct;
    a.maxSameSideRiskPct = p.maxSideRiskPct;
    a.maxPositionPctEquity = p.maxPositionPctEquity;
    l.maxDailyLossPct = p.dailyLossPct;
    l.maxTradesPerDay = std::clamp(whole(p.maxTradesPerDay), 1, 200);
    a.ddHalfPct = p.ddHalfPct;
    a.ddQuarterPct = p.ddQuarterPct;
    a.ddStopPct = p.ddStopPct;
    a.capsOn = true;
    w.riskPct = p.oddsRiskPct;
    w.maxTrades = std::clamp(whole(p.oddsMaxTrades), 1, 20);
    w.maxLeverage = std::clamp(whole(p.oddsMaxLeverage), 1, 100);
    w.maxTotalRiskPct = p.oddsTotalRiskPct;
    w.maxSideRiskPct = p.oddsSideRiskPct;
    w.dailyLossPct = p.oddsDailyLossPct;
    w.capsOn = true;
    // The single-chart AI autopilot's size cap follows the same share of the balance.
    if (equity > 0) l.maxPositionUsdt = std::max(10.0, std::round(equity * p.maxPositionPctEquity / 100.0));
}

std::vector<std::string> planChanges(const RiskPlan& before, const RiskPlan& after) {
    std::vector<std::string> out;
    for (const auto& f : riskFields()) {
        std::string a = fieldValue(f, before.*(f.member)), b = fieldValue(f, after.*(f.member));
        if (a != b) out.push_back(std::string(f.label) + ": " + a + " to " + b);
    }
    return out;
}

json planJson(const RiskPlan& p) {
    json j = json::object();
    for (const auto& f : riskFields()) j[f.key] = p.*(f.member);
    j["by"] = p.by;
    j["reason"] = p.reason;
    return j;
}

std::string riskSystemPrompt() {
    return "You set the risk settings of an automated crypto perpetual-futures trading app for one account. The user "
           "chose how much risk to take (the mode); you choose every setting inside that mode's bounds, fitted to this "
           "account now: its balance, free margin, open trades, drawdown and today's result. A small balance needs each "
           "trade big enough for the exchange's smallest order and fewer trades at once; a large balance needs less "
           "leverage; after losses or in a drawdown lean to the lower part of the bounds. Never leave the bounds. Keep "
           "the settings consistent: risk on one side not above the total, drawdown steps in order (halve, then "
           "quarter, then stop). Answer with JSON only and explain the choice in 'reason' in one to three plain sentences "
           "a non-expert understands.";
}

std::string riskPrompt(RiskMode m, const RiskInputs& in, const RiskPlan& rules) {
    const auto& b = riskBounds(m);
    std::ostringstream o;
    o << "## Mode: " << riskModeName(m) << "\n" << riskModeBlurb(m) << "\n\n";
    o << "## Account now\n";
    o << "- Environment: " << envLabel(in.env) << (in.env == TradeEnv::Live ? " (real money)" : " (no real money)") << "\n";
    o << "- Balance: " << money(in.equity) << " USDT; free margin " << money(in.available) << " USDT; " << in.openPositions
      << " positions open\n";
    o << "- Auto Trader " << (in.autoRunning ? "running" : "stopped") << ", drawdown from its high " << num(in.drawdownPct, 2)
      << "%; Odds trader " << (in.oddsRunning ? "running" : "stopped") << "\n";
    o << "- Today's result: " << num(in.todayPnlPct, 2) << "% of the balance\n";
    if (in.everyCoin)
        o << "- The Auto Trader trades one trend rule on each of the most traded coins, its stops about 8% away (4% to 16%): each trade risks "
             "riskPerTradePct, the open-risk caps decide how many run at once; sizing and pairs are not used\n";
    o << "- The exchange's smallest order is about " << num(in.minOrderUsdt, 0)
      << " USDT on most markets (more on some: BTC is 0.001 BTC)\n\n";
    o << "## Settings to choose (key: meaning, bounds, the built-in rules' choice)\n";
    for (const auto& f : riskFields()) {
        o << "- " << f.key << ": " << f.label << (f.unit[0] ? std::string(" (") + f.unit + ")" : std::string()) << ", "
          << num(b.lo.*(f.member), 2) << " to " << num(b.hi.*(f.member), 2) << ", rules: " << num(rules.*(f.member), 2);
        if (std::string(f.key) == "sizing") o << " (0 = 1/4 Kelly, 1 = 1/2 Kelly, 2 = full Kelly)";
        if (f.whole) o << " (a whole number)";
        o << "\n";
    }
    o << "\nThe built-in rules said: " << rules.reason << "\n";
    o << "\nChoose every setting for this account now.\n";
    return o.str();
}

std::string riskSchema() {
    json props = json::object();
    json req = json::array();
    for (const auto& f : riskFields()) {
        props[f.key] = {{"type", "number"}};
        req.push_back(f.key);
    }
    props["reason"] = {{"type", "string"}};
    req.push_back("reason");
    json schema = {{"type", "object"}, {"properties", props}, {"required", req}, {"additionalProperties", false}};
    return schema.dump();
}

RiskPlan planFromAi(const json& j, RiskMode m, const RiskPlan& rules, const std::string& aiName) {
    RiskPlan p = rules;
    if (j.is_object()) {
        for (const auto& f : riskFields()) {
            auto it = j.find(f.key);
            if (it != j.end() && it->is_number()) p.*(f.member) = it->get<double>();
        }
    }
    p = clampPlan(p, m);
    p.by = aiName;
    std::string why = j.is_object() ? j.value("reason", std::string()) : std::string();
    p.reason = trim(why).empty() ? std::string(riskModeName(m)) + ", chosen by " + aiName + "." : trim(why);
    return p;
}

// ---------------------------------------------------------------------------

RiskTuner::~RiskTuner() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
}

std::string RiskTuner::status() const {
    if (busy_) return aiName_ + " is choosing the settings for the balance...";
    std::lock_guard lock(mu_);
    return status_;
}

bool RiskTuner::due(const RiskSetupSettings& r, const RiskInputs& in, double now) {
    if (!r.on || !(in.equity > 0)) return false;
    if (r.lastAt <= 0) return true;
    if (r.lastMode != static_cast<int>(r.mode) || r.lastEnv != static_cast<int>(in.env)) return true;
    if (r.lastEquity > 0 && std::fabs(in.equity / r.lastEquity - 1.0) * 100.0 >= r.retuneMovePct) return true;
    return now - r.lastAt >= r.retuneHours * 3600.0;
}

void RiskTuner::record(Config& cfg, const RiskInputs& in, const RiskPlan& plan) {
    const RiskPlan before = currentPlan(cfg);
    applyPlan(plan, cfg, in.equity);
    auto& R = cfg.riskSetup;
    R.lastAt = nowSeconds();
    R.lastEquity = in.equity;
    R.lastEnv = static_cast<int>(in.env);
    R.lastMode = static_cast<int>(R.mode);
    R.lastBy = plan.by;
    R.lastReason = plan.reason;
    R.lastChanges = planChanges(before, currentPlan(cfg));
}

bool RiskTuner::tick(Config& cfg, const RiskInputs& in) {
    auto& R = cfg.riskSetup;
    if (!R.on) {
        forced_ = false;
        if (busy_) cancel_ = true;
        if (th_.joinable() && !busy_) {
            th_.join();
            std::lock_guard lock(mu_);
            result_.reset();
        }
        return false;
    }
    // The AI answered.
    if (th_.joinable() && !busy_) {
        th_.join();
        std::optional<ClaudeResult> res;
        {
            std::lock_guard lock(mu_);
            res = std::move(result_);
            result_.reset();
        }
        if (res) {
            if (pendingMode_ != R.mode) {
                forced_ = true;  // the mode changed while it thought: choose again
                return false;
            }
            RiskPlan plan;
            if (res->ok) {
                plan = planFromAi(res->structured, R.mode, pendingRules_, aiName_);
            } else {
                plan = pendingRules_;
                plan.reason = aiName_ + " could not decide (" + res->error + "), so the built-in rules did. " + plan.reason;
            }
            record(cfg, pendingInputs_, plan);
            std::lock_guard lock(mu_);
            status_.clear();
            return true;
        }
    }
    if (busy_) return false;
    const bool forced = forced_.load();
    if (!forced && !due(R, in, nowSeconds())) return false;
    if (!(in.equity > 0)) {
        std::lock_guard lock(mu_);
        status_ = "Waiting for the balance (add the API keys for this account, or wait for it to load).";
        return false;
    }
    forced_ = false;
    RiskPlan rules = rulesPlan(R.mode, in);
    const bool wantsAi = cfg.aiEnabled && R.useAi;
    const bool hasAi = !cfg.useApi || !cfg.aiApiKey.empty();
    if (!wantsAi || !hasAi) {
        if (wantsAi) rules.reason = "No AI key yet, so the built-in rules decided. " + rules.reason;
        record(cfg, in, rules);
        std::lock_guard lock(mu_);
        status_.clear();
        return true;
    }
    ClaudeRequest req = aiRequest(cfg);
    req.systemPrompt = riskSystemPrompt();
    req.jsonSchema = riskSchema();
    req.prompt = riskPrompt(R.mode, in, rules);
    req.timeoutSec = std::clamp(req.timeoutSec, 60, 300);
    pendingRules_ = rules;
    pendingInputs_ = in;
    pendingMode_ = R.mode;
    aiName_ = aiName(cfg);
    busy_ = true;
    cancel_ = false;
    th_ = std::thread([this, req] {
        ClaudeResult r = runAi(req, &cancel_);
        {
            std::lock_guard lock(mu_);
            result_ = std::move(r);
        }
        busy_ = false;
    });
    return false;
}

}  // namespace cw
