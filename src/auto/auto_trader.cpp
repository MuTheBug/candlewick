#include "auto/auto_trader.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <nlohmann/json.hpp>

#include "ai/prompt.hpp"
#include "backtest/engine.hpp"
#include "backtest/library.hpp"
#include "core/log.hpp"
#include "core/util.hpp"
#include "news/news.hpp"
#include "notify/feed.hpp"
#include "trading/risk.hpp"

namespace cw {

using json = nlohmann::json;
using autotrade::ShadowTrade;

namespace {

json statsJson(const bt::Stats& s) {
    return {{"trades", s.trades},         {"wins", s.wins},   {"winRate", s.winRate},
            {"netPct", s.netPct},         {"profitFactor", s.profitFactor},
            {"maxDrawdownPct", s.maxDrawdownPct}, {"avgR", s.avgR}, {"tStat", s.tStat}};
}

bt::Stats statsFrom(const json& j) {
    bt::Stats s;
    if (!j.is_object()) return s;
    s.trades = j.value("trades", 0);
    s.wins = j.value("wins", 0);
    s.winRate = j.value("winRate", 0.0);
    s.netPct = j.value("netPct", 0.0);
    s.profitFactor = j.value("profitFactor", 0.0);
    s.maxDrawdownPct = j.value("maxDrawdownPct", 0.0);
    s.avgR = j.value("avgR", 0.0);
    s.tStat = j.value("tStat", 0.0);
    s.score = s.tStat;
    return s;
}

json insJson(const Instrument& i) {
    return {{"base", i.base},         {"quote", i.quote},           {"tickSizeStr", i.tickSizeStr},
            {"qtyStepStr", i.qtyStepStr}, {"tickSize", i.tickSize}, {"qtyStep", i.qtyStep},
            {"minOrderQty", i.minOrderQty}, {"maxOrderQty", i.maxOrderQty}, {"minNotional", i.minNotional},
            {"maxLeverage", i.maxLeverage}, {"symbolType", i.symbolType}};
}

Instrument insFrom(const std::string& symbol, const json& j) {
    Instrument i;
    i.symbol = symbol;
    i.status = "Trading";
    i.base = j.value("base", std::string());
    i.quote = j.value("quote", std::string("USDT"));
    i.tickSizeStr = j.value("tickSizeStr", i.tickSizeStr);
    i.qtyStepStr = j.value("qtyStepStr", i.qtyStepStr);
    i.tickSize = j.value("tickSize", i.tickSize);
    i.qtyStep = j.value("qtyStep", i.qtyStep);
    i.minOrderQty = j.value("minOrderQty", i.minOrderQty);
    i.maxOrderQty = j.value("maxOrderQty", i.maxOrderQty);
    i.minNotional = j.value("minNotional", i.minNotional);
    i.maxLeverage = j.value("maxLeverage", i.maxLeverage);
    i.symbolType = j.value("symbolType", std::string());
    return i;
}

std::string signedR(double r) { return (r >= 0 ? "+" : "") + fmt(r, 2) + "R"; }

ShadowTrade makeShadow(bool isLong, double entry, double stop, double target, double barTime, double factor) {
    ShadowTrade t;
    t.isLong = isLong;
    t.entry = entry;
    t.stop = stop;
    t.initialStop = stop;
    t.target = target;
    t.entryBarTime = barTime;
    t.lastBarTime = barTime;
    t.factor = factor;
    return t;
}

bool hasOpenShadow(const AutoSlot& s) {
    for (const auto& t : s.shadows)
        if (!t.done) return true;
    return false;
}

}  // namespace

bt::ScanSettings scanSettingsFrom(const Config& cfg, double equity) {
    const auto& a = cfg.autoTrade;
    bt::ScanSettings s;
    s.tfIndex = a.tfIndex;
    s.barKinds = {bt::BarSource::Kind::Candles};
    s.rules = a.rules;
    s.equity = equity;
    const bool every = a.rules == bt::ScanRules::EveryCoin;
    if (a.rules != bt::ScanRules::All) {
        // On candles, where they were measured (docs/tuning-study.md, docs/methods-study.md).
        if (every) s.tfIndices = {bt::kEveryCoinTf};
        else if (a.allTimeframes) s.tfIndices = {7, 10};  // 4h, 1D
        s.searchCompass = s.searchTide = s.searchProof = s.searchOdds = false;
    } else {
        if (a.allTimeframes) s.tfIndices = {4, 5, 6, 7, 8, 9};  // 30m, 1h, 2h, 4h, 6h, 12h
        if (a.searchHeikinAshi) s.barKinds.push_back(bt::BarSource::Kind::HeikinAshi);
        if (a.searchRenko) s.barKinds.push_back(bt::BarSource::Kind::Renko);
        if (a.searchVolume) s.barKinds.push_back(bt::BarSource::Kind::Volume);
        if (a.searchPulse) s.barKinds.push_back(bt::BarSource::Kind::Pulse);
        s.searchCompass = a.searchCompass;
        s.searchTide = a.searchTide;
        s.searchProof = a.searchProof;
        s.searchOdds = a.searchOdds;
    }
    s.bars = a.bars;
    s.universe = a.universe;
    s.minTurnoverMillions = a.minTurnoverMillions;
    s.turnoverFloorMillions = a.fillUniverse ? 5.0 : 0.0;
    for (size_t p = 0, q; p < a.symbols.size(); p = q + 1) {
        q = a.symbols.find_first_of(", ", p);
        if (q == std::string::npos) q = a.symbols.size();
        std::string sym = toUpper(trim(a.symbols.substr(p, q - p)));
        if (!sym.empty()) s.symbols.push_back(sym);
    }
    s.picks = a.pairs;
    s.useAi = a.aiInScan && cfg.aiEnabled && !every;  // with every coin there is no pick to review
    s.tailorPairs = s.useAi && a.rules == bt::ScanRules::All ? a.tailorPairs : 0;  // the AI designs rules only when everything is searched
    s.useNews = a.useNews && !every;
    s.cryptoOnly = a.cryptoOnly;
    s.kellyFraction = kellyFractionFor(a.sizing);
    s.maxRiskPct = cfg.autopilot.limits.maxRiskPerTradePct;
    return s;
}

const char* traderName(TraderRole role) {
    return role == TraderRole::Odds      ? "Odds trader"
           : role == TraderRole::Gainers ? "Gainers trader"
           : role == TraderRole::Echo    ? "Echo trader"
                                         : "Auto Trader";
}

void SymbolClaims::set(TraderRole who, std::set<std::string> symbols) {
    std::lock_guard lock(mu_);
    held_[static_cast<int>(who)] = std::move(symbols);
}

void SymbolClaims::add(TraderRole who, const std::string& symbol) {
    std::lock_guard lock(mu_);
    held_[static_cast<int>(who)].insert(symbol);
}

bool SymbolClaims::heldByOther(TraderRole me, const std::string& symbol) const {
    std::lock_guard lock(mu_);
    for (const auto& [who, set] : held_)
        if (who != static_cast<int>(me) && set.count(symbol)) return true;
    return false;
}

AutoTrader::AutoTrader(std::shared_ptr<Broker> broker, std::string marketRest, Config cfg, TraderRole role,
                       std::shared_ptr<SymbolClaims> claims)
    : broker_(std::move(broker)), marketRest_(std::move(marketRest)), cfg_(std::move(cfg)), role_(role), claims_(std::move(claims)),
      rest_(marketRest_) {
    st_.env = broker_->env();
    st_.role = role_;
    if (role_ == TraderRole::Gainers) {
        // Its own settings in the watch's place: the code that runs a watch is shared.
        cfg_.autoTrade.watch = cfg_.autoTrade.gainers;
        cfg_.autoTrade.watch.tfIndex = 5;
        cfg_.autoTrade.watch.joinOpen = false;
    }
    if (watcher()) {
        // Only the Odds chart's calls (or the Gainers radar's setups): no scans, no AI.
        cfg_.autoTrade.scanPairs = false;
        cfg_.autoTrade.mode = AutoMode::Rules;
    } else {
        cfg_.autoTrade.watch.on = false;  // the Odds trader's
    }
    if (!cfg_.aiEnabled) {
        // AI is turned off: the rules alone trade, and scans run without the AI.
        cfg_.autoTrade.mode = AutoMode::Rules;
        cfg_.autoTrade.aiInScan = false;
        cfg_.autoTrade.tailorPairs = 0;
    }
    st_.watch = cfg_.autoTrade.watch;
    notify_ = std::make_unique<Notifier>(cfg_.telegramToken, cfg_.alerts.telegramChatId);
    st_.alertsOn = notify_->enabled();
}

AutoTrader::~AutoTrader() { stop(); }

std::string AutoTrader::statePath(TradeEnv env, TraderRole role) {
    std::string name = env == TradeEnv::Live ? "live" : env == TradeEnv::Testnet ? "testnet" : env == TradeEnv::Demo ? "demo" : "paper";
    return dataDir() + (role == TraderRole::Odds ? "/odds_state_" : role == TraderRole::Gainers ? "/gainers_state_" : "/auto_state_") + name +
           ".json";
}

std::set<std::string> AutoTrader::savedOpenSymbols(TradeEnv env, TraderRole role) {
    std::set<std::string> out;
    auto text = readFile(statePath(env, role));
    if (!text) return out;
    try {
        json j = json::parse(*text);
        if (j.contains("slots") && j["slots"].is_array())
            for (const auto& sj : j["slots"])
                if (sj.value("open", json::object()).value("active", false)) out.insert(sj.value("symbol", std::string()));
    } catch (...) {
    }
    out.erase(std::string());
    return out;
}

int AutoTrader::migrateWatchSlots(TradeEnv env) {
    static std::mutex mu;
    std::lock_guard lock(mu);
    auto text = readFile(statePath(env, TraderRole::Auto));
    if (!text) return 0;
    json a;
    try {
        a = json::parse(*text);
    } catch (...) {
        return 0;
    }
    if (!a.contains("slots") || !a["slots"].is_array()) return 0;
    json keep = json::array(), moved = json::array();
    for (const auto& sj : a["slots"]) (sj.value("watch", false) ? moved : keep).push_back(sj);
    if (moved.empty()) return 0;
    json o;
    if (auto ot = readFile(statePath(env, TraderRole::Odds))) {
        try {
            o = json::parse(*ot);
        } catch (...) {
            o = nullptr;
        }
    }
    if (!o.is_object()) o = {{"version", 1}, {"env", static_cast<int>(env)}, {"savedAt", nowSeconds()}};
    if (!o.contains("slots") || !o["slots"].is_array()) o["slots"] = json::array();
    for (const auto& sj : moved) {
        const std::string sym = sj.value("symbol", std::string());
        bool there = false;
        for (const auto& x : o["slots"]) there = there || x.value("symbol", std::string()) == sym;
        if (!there) o["slots"].push_back(sj);
    }
    writeFile(statePath(env, TraderRole::Odds), o.dump(1));
    a["slots"] = keep;
    writeFile(statePath(env, TraderRole::Auto), a.dump(1));
    return static_cast<int>(moved.size());
}

void AutoTrader::setLimits(const Config& cfg) {
    std::lock_guard lock(mu_);
    limitsRequest_ = cfg;
}

bool AutoTrader::capsOn() const { return watcher() ? cfg_.autoTrade.watch.capsOn : cfg_.autoTrade.capsOn; }

void AutoTrader::publishClaims() {
    if (!claims_) return;
    std::set<std::string> mine;
    {
        std::lock_guard lock(mu_);
        for (const auto& s : st_.slots)
            if (s.open.active) mine.insert(s.symbol);
    }
    claims_->set(role_, std::move(mine));
}

void AutoTrader::start() {
    if (running_) return;
    stop_ = false;
    running_ = true;
    th_ = std::thread([this] {
        try {
            loop();
        } catch (const std::exception& e) {
            log(std::string("stopped by an error: ") + e.what());
            alert(1, std::string(traderName(role_)) + " stopped by an error: " + e.what());
        }
        running_ = false;
        setPhase("stopped");
    });
}

void AutoTrader::stop(bool announce) {
    announceStop_ = announce;
    stop_ = true;
    if (th_.joinable()) th_.join();
    running_ = false;
}

void AutoTrader::resumePair(const std::string& symbol) {
    std::lock_guard lock(mu_);
    resumeRequests_.insert(symbol);
}

void AutoTrader::pin(AutoSlot slot) {
    slot.pinned = true;
    std::lock_guard lock(mu_);
    unpinRequests_.erase(slot.symbol);
    pinRequests_.push_back(std::move(slot));
}

void AutoTrader::unpin(const std::string& symbol) {
    std::lock_guard lock(mu_);
    unpinRequests_.insert(symbol);
}

bool AutoTrader::unpinSaved(TradeEnv env, const std::string& symbol) {
    auto text = readFile(statePath(env));
    if (!text) return false;
    json j;
    try {
        j = json::parse(*text);
    } catch (...) {
        return false;
    }
    bool changed = false;
    if (j.contains("slots") && j["slots"].is_array())
        for (auto& sj : j["slots"])
            if (sj.value("symbol", std::string()) == symbol && sj.value("pinned", false)) {
                sj["pinned"] = false;
                sj["retiring"] = true;  // dropped once flat
                changed = true;
            }
    if (changed) writeFile(statePath(env), j.dump(1));
    return changed;
}

void AutoTrader::setWatch(OddsWatchSettings w) {
    std::lock_guard lock(mu_);
    watchRequest_ = std::move(w);
}

bool AutoTrader::stopWatchSaved(TradeEnv env, TraderRole role) {
    if (role == TraderRole::Odds) migrateWatchSlots(env);
    auto text = readFile(statePath(env, role));
    if (!text) return false;
    json j;
    try {
        j = json::parse(*text);
    } catch (...) {
        return false;
    }
    bool changed = false;
    if (j.contains("slots") && j["slots"].is_array())
        for (auto& sj : j["slots"])
            if (sj.value("watch", false) && !sj.value("retiring", false)) {
                sj["pinned"] = false;
                sj["retiring"] = true;  // dropped once flat
                changed = true;
            }
    if (changed) writeFile(statePath(env, role), j.dump(1));
    return changed;
}

AutoStatus AutoTrader::status() const {
    std::lock_guard lock(mu_);
    AutoStatus s = st_;
    s.running = running_;
    return s;
}

void AutoTrader::testSetSlots(std::vector<AutoSlot> slots) {
    std::lock_guard lock(mu_);
    st_.slots = std::move(slots);
}

void AutoTrader::log(const std::string& text) {
    std::string line = fmtTime(nowSeconds(), true, true) + "  " + text;
    {
        std::lock_guard lock(mu_);
        st_.log.push_back(line);
        while (st_.log.size() > 400) st_.log.pop_front();
    }
    logTrade((gainers() ? "[gainers] " : watcher() ? "[odds] " : "[auto] ") + text);
    appendLine(dataDir() + "/journal.jsonl",
               json({{"stage", gainers() ? "gainers-trader" : watcher() ? "odds-trader" : "auto-trader"}, {"time", fmtTime(nowSeconds(), false, true)}, {"env", envLabel(st_.env)},
                     {"event", text}})
                   .dump());
    if (sink_) sink_(line);
}

void AutoTrader::alert(int kind, const std::string& text) {
    // The app shows these as notifications (also from a VPS), with or without Telegram.
    feed::publish(kind, std::string("[") + envLabel(st_.env) + "] " + text);
    if (!notify_ || !notify_->enabled()) return;
    const auto& a = cfg_.alerts;
    if ((kind == 0 && !a.trades) || (kind == 1 && !a.problems) || (kind == 2 && !a.daily)) return;
    notify_->send(std::string("[") + envLabel(st_.env) + "] " + text);
}

void AutoTrader::setPhase(const std::string& p) {
    std::lock_guard lock(mu_);
    st_.phase = p;
}

bool AutoTrader::sleepFor(double seconds) {
    double until = monoSeconds() + seconds;
    while (!stop_ && monoSeconds() < until) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    return !stop_;
}

void AutoTrader::refreshAccount(bool force) {
    double now = monoSeconds();
    if (!force && now - lastRefresh_ < 10) return;
    lastRefresh_ = now;
    broker_->refresh();
    Account a = broker_->account();
    long today = static_cast<long>(std::floor(nowSeconds() / 86400.0));
    const auto& at = cfg_.autoTrade;
    std::vector<std::string> notes;  // logged after the lock is released
    std::string daily, problem;
    {
        std::lock_guard lock(mu_);
        st_.account = a;
        if (a.valid && a.equity > 0) {
            if (resetHwm_) {
                resetHwm_ = false;
                st_.highWater = a.equity;
                st_.drawdownStop = false;
                notes.push_back("high-water mark reset to the current equity " + fmt(a.equity, 2) + " USDT");
            }
            st_.highWater = std::max(st_.highWater, a.equity);
            st_.drawdownPct = (st_.highWater - a.equity) / st_.highWater * 100.0;
            // The Odds trader risks what you set on every trade: no drawdown scaling.
            double scale = watcher() ? 1.0 : autotrade::drawdownScale(st_.drawdownPct, at.ddHalfPct, at.ddQuarterPct, at.ddStopPct);
            if (scale == 0 && !st_.drawdownStop) {
                st_.drawdownStop = true;
                problem = "DRAWDOWN STOP: equity is " + fmt(st_.drawdownPct, 1) + "% below its high (" +
                          fmt(st_.highWater, 2) + " USDT). No new trades until you reset the high-water mark; open "
                          "positions keep their stops.";
                notes.push_back(problem);
            }
            if (st_.drawdownStop) scale = 0;
            if (scale != st_.riskScale) {
                if (scale > 0) {
                    notes.push_back("drawdown " + fmt(st_.drawdownPct, 1) + "% from the high-water mark: risk per trade now x" +
                                    fmt(scale, 2));
                    if (scale < st_.riskScale) problem = notes.back();
                }
                st_.riskScale = scale;
            }
        }
        if (today != day_ && a.valid) {
            if (day_ >= 0 && st_.dayStartEquity > 0) {
                double ch = (a.equity - st_.dayStartEquity) / st_.dayStartEquity * 100.0;
                daily = "day summary " + fmtTime(day_ * 86400.0, false).substr(0, 10) + ": equity " + fmt(a.equity, 2) +
                        " USDT (" + (ch >= 0 ? "+" : "") + fmt(ch, 2) + "%), " + std::to_string(st_.tradesToday) +
                        " trades, drawdown " + fmt(st_.drawdownPct, 1) + "% from the high";
                const AiValue& v = st_.aiValue;
                if (v.signals > 0 && cfg_.autoTrade.mode == AutoMode::RulesAiCheck)
                    daily += "; AI check so far: rules alone " + signedR(v.rulesR) + ", with the AI " + signedR(v.withAiR) +
                             " over " + std::to_string(v.signals) + " signals";
                if (cfg_.autoTrade.mode == AutoMode::AiDecides && (v.aiTrades > 0 || v.signals > 0))
                    daily += "; AI's own trades " + signedR(v.aiTradesR) + " vs the rules alone " + signedR(v.rulesR);
            }
            day_ = today;
            st_.tradesToday = 0;
            st_.haltedToday = false;
            st_.dayStartEquity = a.equity;
        }
    }
    for (const auto& n : notes) log(n);
    if (!problem.empty()) alert(1, problem);
    if (!daily.empty()) {
        log(daily);
        alert(2, daily);
    }
}

void AutoTrader::pollPrices() {
    double now = monoSeconds();
    if (now - lastPrices_ < 5) return;
    lastPrices_ = now;
    std::string err;
    auto list = rest_.tickers(Category::Linear, &err);
    if (list.empty()) return;
    std::vector<std::string> watch;
    {
        std::lock_guard lock(mu_);
        for (const auto& s : st_.slots) watch.push_back(s.symbol);
    }
    for (const auto& p : broker_->positions()) watch.push_back(p.symbol);
    for (auto& t : list) {
        if (broker_->env() == TradeEnv::Paper && std::find(watch.begin(), watch.end(), t.symbol) != watch.end())
            broker_->onPrice(t.symbol, t.last);  // the paper simulator needs prices to fill stops and targets
        tickers_[t.symbol] = std::move(t);
    }
}

RiskLimits AutoTrader::limitsNow() const {
    RiskLimits l = cfg_.autopilot.limits;
    Account a;
    {
        std::lock_guard lock(mu_);
        a = st_.account;
    }
    if (watcher()) {
        // Its own limits: risk per trade and leverage as set, no size cap but the margin,
        // and the daily loss limit only while the caps are on.
        const auto& w = cfg_.autoTrade.watch;
        l.maxRiskPerTradePct = w.riskPct;
        l.maxLeverage = std::max(1, w.maxLeverage);
        l.maxPositionUsdt = 1e15;
        l.maxTradesPerDay = 1000000;
        l.maxDailyLossPct = w.capsOn ? w.dailyLossPct : 1e9;
        l.minRewardRisk = 0;  // a near target before a far stop is the design
        l.requireStopLoss = true;
        l.allowShorts = true;
        return l;
    }
    if (!cfg_.autoTrade.capsOn) l.maxDailyLossPct = 1e9;
    // Position size cap follows the account: a share of equity.
    l.maxPositionUsdt = std::max(0.0, a.equity * cfg_.autoTrade.maxPositionPctEquity / 100.0);
    l.maxTradesPerDay = std::max(l.maxTradesPerDay, cfg_.autoTrade.pairs * 2);
    if (cfg_.autoTrade.rules == bt::ScanRules::EveryCoin) l.maxTradesPerDay = std::max(l.maxTradesPerDay, cfg_.autoTrade.universe);
    return l;
}

double AutoTrader::openRiskPct(int side) const {
    double equity;
    std::vector<std::string> mine;
    {
        std::lock_guard lock(mu_);
        equity = st_.account.equity;
        // The Odds trader counts only its own trades; the Auto Trader its pairs' positions.
        for (const auto& s : st_.slots)
            if (!watcher() || s.open.active) mine.push_back(s.symbol);
    }
    if (equity <= 0) return 0;
    double risk = 0;
    for (const auto& p : broker_->positions()) {
        if (std::find(mine.begin(), mine.end(), p.symbol) == mine.end() || heldByOther(p.symbol)) continue;
        if (side > 0 && p.size <= 0) continue;
        if (side < 0 && p.size >= 0) continue;
        double stop = p.stopLoss > 0 ? p.stopLoss : p.entry * (p.size > 0 ? 0.9 : 1.1);  // no stop: assume 10%
        // A stop already past the entry locks in profit: no risk left.
        double r = (p.size > 0 ? p.entry - stop : stop - p.entry) * std::fabs(p.size);
        risk += std::max(0.0, r);
    }
    return risk / equity * 100.0;
}

int AutoTrader::everyCoinTrades() const {
    const auto& a = cfg_.autoTrade;
    const double each = std::max(0.01, cfg_.autopilot.limits.maxRiskPerTradePct);
    const int most = a.symbols.empty() ? a.universe : 20;
    return a.capsOn ? std::clamp(static_cast<int>(std::ceil(a.maxTotalRiskPct / each)) + 1, 1, std::max(1, most)) : most;
}

double AutoTrader::riskRoomPct(bool isLong) const {
    if (!capsOn()) return 1e9;  // caps off: no limit on open risk
    const double capTotal = watcher() ? cfg_.autoTrade.watch.maxTotalRiskPct : cfg_.autoTrade.maxTotalRiskPct;
    const double capSide = watcher() ? cfg_.autoTrade.watch.maxSideRiskPct : cfg_.autoTrade.maxSameSideRiskPct;
    double total = capTotal - openRiskPct(0);
    double side = capSide - openRiskPct(isLong ? 1 : -1);
    return std::min(total, side);
}

void AutoTrader::startScan() {
    rescan_ = false;
    {
        std::lock_guard lock(mu_);
        scanStatus_ = "starting";
    }
    const auto& a = cfg_.autoTrade;
    if (a.rules == bt::ScanRules::EveryCoin)
        log(a.symbols.empty() ? "looking up the " + std::to_string(a.universe) + " most traded coins of the last 30 days" : "reading your coins");
    else
        log("scanning " + std::string(a.symbols.empty() ? "the " + std::to_string(a.universe) + " most liquid USDT perpetuals" : "your symbols") +
            (!a.allTimeframes                     ? " on " + std::string(kTimeframes[static_cast<size_t>(a.tfIndex)].label)
             : a.rules == bt::ScanRules::Trend ? " for the trend rules on 4h and 1D"
                                               : " on every timeframe from 30m to 12h"));
    double equity;
    {
        std::lock_guard lock(mu_);
        equity = st_.account.equity;
    }
    bt::ScanSettings s = scanSettingsFrom(cfg_, equity);
    scanFuture_ = std::async(std::launch::async, [this, s] {
        return bt::runScan(marketRest_, s, aiRequest(cfg_), aiName(cfg_), &stop_, [this](const std::string& st, float) {
            std::lock_guard lock(mu_);
            scanStatus_ = st;
        });
    });
}

void AutoTrader::applyScan(bt::ScanResult r) {
    const auto& a = cfg_.autoTrade;
    std::vector<std::string> notes;
    std::string summary;
    std::string failure;
    {
        std::lock_guard lock(mu_);
        st_.aiCost += r.aiCost;
        st_.aiTokens += r.aiTokens;
        st_.nextScanAt = nowSeconds() + a.rescanHours * 3600.0;
        if (!r.error.empty()) {
            st_.nextScanAt = nowSeconds() + 1800;
            failure = "scan failed: " + r.error + " (retry in 30 min)";
            st_.scan = std::move(r);
        } else {
            // Rotate: keep slots that are still picked, retire the others, add new picks.
            // Strategies you pinned stay as they are.
            for (auto& slot : st_.slots)
                if (!slot.pinned) slot.retiring = std::find(r.picks.begin(), r.picks.end(), slot.symbol) == r.picks.end();
            for (const auto& sym : r.picks) {
                const bt::PairResult* pr = r.find(sym);
                if (!pr) continue;
                auto it = std::find_if(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s2) { return s2.symbol == sym; });
                if (it != st_.slots.end() && it->pinned) {
                    notes.push_back(sym + ": picked by the scan, but you pinned your own strategy there; keeping yours");
                    continue;
                }
                AutoSlot* slot = nullptr;
                if (it == st_.slots.end()) {
                    st_.slots.push_back(AutoSlot{});
                    slot = &st_.slots.back();
                    slot->symbol = sym;
                    slot->tfIndex = pr->tfIndex;
                } else {
                    slot = &*it;
                }
                // A market the Odds watch let go of (its trade still open) now belongs to the scan.
                const bool wasWatch = slot->watch;
                slot->watch = false;
                slot->odds.reset();
                bool newStrategy = wasWatch || slot->spec.name != pr->best.spec.name || slot->tfIndex != pr->tfIndex ||
                                   !(slot->source == pr->source);
                slot->source = pr->source;
                if (newStrategy) {
                    // Start with the next bar close, like the backtest (signal on close, fill at the next open).
                    slot->tfIndex = pr->tfIndex;
                    double tfs = kTimeframes[static_cast<size_t>(slot->tfIndex)].seconds;
                    slot->lastBar = std::floor(nowSeconds() / tfs) * tfs - tfs;
                }
                if (newStrategy && !slot->spec.name.empty()) {
                    // A different strategy starts a fresh live record.
                    slot->live = {};
                    slot->shadows.clear();
                    if (slot->paused) notes.push_back(sym + ": new strategy from the scan, pause lifted");
                    slot->paused = false;
                    slot->pauseReason.clear();
                } else if (slot->paused && r.everyCoin) {
                    notes.push_back(sym + ": pause lifted, it is now one of every coin traded");
                    slot->paused = false;
                    slot->pauseReason.clear();
                } else if (slot->paused) {
                    notes.push_back(sym + ": picked again with the same strategy, stays paused (" + slot->pauseReason + ")");
                }
                slot->every = r.everyCoin;
                slot->historyBars = r.everyCoin ? bt::kEveryCoinBars : 0;
                slot->retiring = false;
                slot->ins = pr->ins;
                slot->spec = pr->best.spec;
                slot->train = pr->best.result.train;
                slot->test = pr->best.result.test;
                slot->verdict = pr->best.result.verdict;
                slot->expect = {pr->best.result.train.avgR, pr->best.result.maxLossStreak, pr->best.result.maxDrawdownR};
                slot->riskPct = pr->riskPct;
                slot->kellyPct = pr->kellyPct;
            }
            summary = "scan done: ";
            if (r.picks.empty()) summary += "no pair passed validation, nothing to trade until the next scan";
            if (r.everyCoin) {
                summary = "trading " + std::string(bt::kHiLoStrategy) + " on " + std::to_string(r.picks.size()) + " coins, 4h, " +
                          fmt(r.pairs.front().riskPct, 2) + "% risk a trade: ";
                for (size_t i = 0; i < r.picks.size(); ++i) summary += (i ? ", " : "") + r.picks[i];
            }
            for (size_t i = 0; i < r.picks.size() && !r.everyCoin; ++i) {
                const auto* pr = r.find(r.picks[i]);
                summary += (i ? ", " : "") + r.picks[i] + " " + kTimeframes[static_cast<size_t>(pr->tfIndex)].label +
                           (pr->source.plain() ? "" : " " + pr->source.shortLabel()) + " (" +
                           pr->best.spec.name + ", risk " + fmt(pr->riskPct, 2) + "%)";
            }
            st_.scan = std::move(r);
            st_.restored = false;
            st_.phase = "trading";
        }
    }
    for (const auto& n : notes) log(n);
    if (!failure.empty()) {
        log(failure);
        alert(1, failure);
    }
    if (!summary.empty()) {
        log(summary);
        alert(0, summary);
    }
    saveState();
}

void AutoTrader::applyRequests() {
    std::set<std::string> req;
    std::vector<AutoSlot> pins;
    std::set<std::string> unpins;
    std::optional<OddsWatchSettings> watch;
    std::optional<Config> limits;
    {
        std::lock_guard lock(mu_);
        req.swap(resumeRequests_);
        pins.swap(pinRequests_);
        unpins.swap(unpinRequests_);
        watch.swap(watchRequest_);
        limits.swap(limitsRequest_);
    }
    if (limits) {
        // The risk settings you changed while it runs (the rest stays as it started).
        auto& A = cfg_.autoTrade;
        const bool capsWere = A.capsOn;
        cfg_.autopilot.limits = limits->autopilot.limits;
        A.capsOn = limits->autoTrade.capsOn;
        A.maxTotalRiskPct = limits->autoTrade.maxTotalRiskPct;
        A.maxSameSideRiskPct = limits->autoTrade.maxSameSideRiskPct;
        A.maxPositionPctEquity = limits->autoTrade.maxPositionPctEquity;
        A.sizing = limits->autoTrade.sizing;
        A.ddHalfPct = limits->autoTrade.ddHalfPct;
        A.ddQuarterPct = limits->autoTrade.ddQuarterPct;
        A.ddStopPct = limits->autoTrade.ddStopPct;
        if (!watcher() && A.pairs != limits->autoTrade.pairs) {
            log("pairs at once: " + std::to_string(A.pairs) + " to " + std::to_string(limits->autoTrade.pairs) + " (from the next scan)");
            A.pairs = limits->autoTrade.pairs;
        }
        {
            std::lock_guard lock(mu_);
            for (auto& s : st_.slots)
                if (s.every) s.riskPct = cfg_.autopilot.limits.maxRiskPerTradePct;
        }
        if (!watcher() && capsWere != A.capsOn)
            log(A.capsOn ? "caps on: open risk at most " + fmt(A.maxTotalRiskPct, 2) + "% in total and " + fmt(A.maxSameSideRiskPct, 2) +
                               "% on one side; daily loss limit " + fmt(cfg_.autopilot.limits.maxDailyLossPct, 2) + "%"
                         : "caps OFF: no limit on open risk and no daily loss limit");
    }
    if (watch && watcher()) refreshWatch(*watch);
    std::vector<std::string> pinNotes;
    if (!pins.empty() || !unpins.empty()) {
        std::lock_guard lock(mu_);
        for (auto& p : pins) {
            auto it = std::find_if(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s) { return s.symbol == p.symbol; });
            if (it != st_.slots.end()) {
                // A position opened by the old strategy stays managed (and scored) by the new one.
                p.open = it->open;
                p.entryBarTime = it->entryBarTime;
                const bool wasWatch = it->watch;
                *it = std::move(p);
                pinNotes.push_back(it->symbol + ": now trading your strategy \"" + it->spec.name + "\"" +
                                   (wasWatch ? " (the Odds watch leaves it to yours)" : " (replaces the scan's)"));
            } else {
                st_.slots.push_back(std::move(p));
                pinNotes.push_back(st_.slots.back().symbol + ": now trading your strategy \"" + st_.slots.back().spec.name + "\" on " +
                                   kTimeframes[static_cast<size_t>(st_.slots.back().tfIndex)].label +
                                   (st_.slots.back().source.plain() ? "" : " " + st_.slots.back().source.shortLabel()));
            }
        }
        for (auto& s : st_.slots)
            if (s.pinned && unpins.count(s.symbol)) {
                s.pinned = false;
                s.retiring = true;  // managed until flat, then dropped
                s.state = "stopped by you; any open position is managed until it closes";
                pinNotes.push_back(s.symbol + ": your strategy stopped (an open position keeps its stop and is managed until flat)");
            }
    }
    for (const auto& n : pinNotes) log(n);
    if (!pinNotes.empty()) saveState();
    if (req.empty()) return;
    std::vector<std::string> resumed;
    {
        std::lock_guard lock(mu_);
        for (auto& s : st_.slots) {
            if (!s.paused || (!req.count("*") && !req.count(s.symbol))) continue;
            s.paused = false;
            s.pauseReason.clear();
            // Fresh limits from here; the totals are kept.
            s.live.lossStreak = 0;
            s.live.peakR = s.live.sumR;
            s.live.drawdownR = 0;
            s.state = "resumed, waiting for the next bar";
            resumed.push_back(s.symbol);
        }
    }
    for (const auto& sym : resumed) log(sym + ": resumed by you");
    if (!resumed.empty()) saveState();
}

void AutoTrader::trackClosedTrades() {
    std::vector<std::string> watching;
    {
        std::lock_guard lock(mu_);
        for (const auto& s : st_.slots)
            if (s.open.active) watching.push_back(s.symbol);
    }
    if (watching.empty()) return;
    std::vector<Fill> fills;
    bool fillsLoaded = false;
    std::vector<std::pair<int, std::string>> messages;  // (alert kind or -1, text)
    for (const auto& sym : watching) {
        if (!broker_->positionsFor(sym).empty()) continue;
        if (!fillsLoaded) {
            fills = broker_->fills();
            fillsLoaded = true;
        }
        double last = tickers_.count(sym) ? tickers_[sym].last : 0;
        std::lock_guard lock(mu_);
        auto it = std::find_if(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s) { return s.symbol == sym; });
        if (it == st_.slots.end() || !it->open.active) continue;
        AutoSlot& slot = *it;
        OpenTrade o = slot.open;
        slot.open = {};
        int pd = decimalsOf(slot.ins.tickSizeStr);
        double exit = autotrade::exitFromFills(fills, sym, o.isLong, o.time);
        bool estimated = false;
        if (exit <= 0) {
            if (o.time < startedAt_ || last <= 0) {
                messages.push_back({-1, sym + ": position closed while the " + std::string(traderName(role_)) + " was off; exit price unknown, not scored"});
                continue;
            }
            exit = last;
            estimated = true;
        }
        if (o.initialStop <= 0 || o.entry <= 0) {
            messages.push_back({-1, sym + ": position closed at " + fmt(exit, pd) + " (no initial stop recorded, not scored)"});
            continue;
        }
        double r = autotrade::tradeR(o.isLong, o.entry, exit, o.initialStop);
        auto pc = autotrade::recordTrade(slot.live, r, slot.expect);
        if (o.byAi) {
            ++st_.aiValue.aiTrades;
            st_.aiValue.aiTradesR += r;
        }
        messages.push_back({0, sym + ": " + (o.isLong ? "long" : "short") + " closed at " + fmt(exit, pd) +
                                   (estimated ? " (about)" : "") + ", " + signedR(r) + "; live record " +
                                   std::to_string(slot.live.trades) + " trades, " + signedR(slot.live.sumR)});
        // The Odds trader rests on a market after a loss there: broken calls come in runs.
        const double restH = cfg_.autoTrade.watch.pauseHours;
        if (role_ == TraderRole::Odds && slot.watch && r < 0 && restH > 0) {
            slot.restUntil = nowSeconds() + restH * 3600.0;
            messages.push_back({-1, sym + ": rests " + fmt(restH, 0) + " h after a loss: no new trade here before " +
                                        fmtTime(slot.restUntil, false).substr(5, 11) + " UTC"});
        }
        // Every coin was tested without dropping any after a bad run: the account's limits guard it.
        if (pc.pause && cfg_.autoTrade.watchdog && !watcher() && !slot.every && !slot.paused) {
            slot.paused = true;
            slot.pauseReason = pc.reason;
            slot.state = "PAUSED: " + pc.reason;
            messages.push_back({1, sym + ": PAUSED by the watchdog - " + pc.reason +
                                       (slot.watch ? ". The Odds watch opens no new trades on it until you resume it."
                                                   : ". No new trades on it until you resume it or a scan gives it a new strategy.")});
        }
    }
    for (const auto& [kind, text] : messages) {
        log(text);
        if (kind >= 0) alert(kind, text);
    }
    if (!messages.empty()) {
        joinDirty_ = true;  // a trade is free again
        publishClaims();
        saveState();
    }
}

MarketSnapshot AutoTrader::snapshotFor(const AutoSlot& slot, const std::vector<Candle>& closed) {
    MarketSnapshot m;
    m.category = Category::Linear;
    m.symbol = slot.symbol;
    m.tf = kTimeframes[static_cast<size_t>(slot.tfIndex)];
    m.candles = closed;
    if (auto it = tickers_.find(slot.symbol); it != tickers_.end()) m.ticker = it->second;
    m.ins = slot.ins;
    if (cfg_.autoTrade.useNews) {
        auto all = news::sharedFeed().get(900);
        m.news = news::forCoin(all, slot.ins.base, 5);
        m.marketNews = news::latest(all, 5);
    }
    return m;
}

void AutoTrader::advanceShadows(AutoSlot& slot, bt::Evaluator& ev) {
    for (auto& t : slot.shadows) {
        if (t.done || !autotrade::advanceShadow(t, slot.spec, ev)) continue;
        {
            std::lock_guard lock(mu_);
            AiValue& v = st_.aiValue;
            ++v.signals;
            v.rulesR += t.r;
            v.withAiR += t.r * t.factor;
            if (t.factor <= 0) ++v.skipped;
        }
        if (cfg_.autoTrade.mode == AutoMode::RulesAiCheck && t.factor < 1)
            log(slot.symbol + ": the rule trade the AI " + (t.factor <= 0 ? "skipped" : "shrank to x" + fmt(t.factor, 2)) +
                " ended " + signedR(t.r) + " (" + t.reason + ")");
    }
    slot.shadows.erase(std::remove_if(slot.shadows.begin(), slot.shadows.end(), [](const ShadowTrade& t) { return t.done; }),
                       slot.shadows.end());
}

void AutoTrader::handleBar(AutoSlot& slot, const std::vector<Candle>& closed) {
    // Signals on the pair's bars (candles, Heikin-Ashi, Renko or volume candles); orders at market prices.
    bt::SignalSeries sig = slot.source.plain() ? bt::SignalSeries{} : bt::makeSignalSeries(closed, slot.source);
    bt::Evaluator ev = slot.source.plain() ? bt::Evaluator(closed) : bt::Evaluator(sig.bars, closed, sig.realIndex);
    const size_t i = closed.size() - 1;
    const auto [firstNew, endNew] = bt::barsCompletedAt(ev, i);
    // Entry signal on any bar the last candle completed; `at` = the bar that gave it.
    auto entrySignal = [&](size_t* at) {
        int signal = 0;
        for (size_t b = firstNew; b < endNew; ++b) {
            int s = 0;
            if (slot.spec.allowLong && ev.check(slot.spec.entryLong, b)) s = 1;
            else if (slot.spec.allowShort && ev.check(slot.spec.entryShort, b)) s = -1;
            if (s != 0) {
                signal = s;
                *at = b;
            }
        }
        return signal;
    };
    advanceShadows(slot, ev);
    std::optional<Position> pos;
    for (auto& p : broker_->positionsFor(slot.symbol)) pos = p;
    if (pos && !slot.open.active && heldByOther(slot.symbol)) {
        // Another trader's trade (Odds, Gainers or Echo): it manages it; no new trade here until it closes.
        slot.state = "another trader (Odds, Gainers or Echo) has a trade open on it; waiting until it closes";
        return;
    }
    if (pos) manageOpen(slot, *pos, ev, closed);

    if (cfg_.autoTrade.mode == AutoMode::AiDecides) {
        // Follow what the rules alone would do, to measure the AI against them.
        if (!slot.retiring && !hasOpenShadow(slot)) {
            size_t at = 0;
            int signal = entrySignal(&at);
            double st = 0, tg = 0;
            if (signal != 0 && bt::tradeLevels(slot.spec, ev, at, signal > 0, closed[i].c, &st, &tg))
                slot.shadows.push_back(makeShadow(signal > 0, closed[i].c, st, tg, closed[i].t, 1.0));
        }
        if (slot.paused && !pos) {
            slot.state = "PAUSED: " + slot.pauseReason;
            return;
        }
        if (!slot.retiring || pos) aiDecide(slot, closed);
        return;
    }
    if (pos) return;  // managed above
    if (slot.retiring) {
        slot.state = "retired (no position)";
        return;
    }
    if (slot.paused) {
        slot.state = "PAUSED: " + slot.pauseReason;
        return;
    }
    bool sittingOut = cfg_.autoTrade.mode == AutoMode::RulesAiCheck && hasOpenShadow(slot);
    if (firstNew == endNew) {
        slot.state = "no new " + slot.source.barWord() + " on the last candle";
        return;
    }
    size_t at = endNew - 1;
    int signal = entrySignal(&at);
    if (signal == 0 || sittingOut) {
        // While the rule trade the AI skipped is still running on paper, the rules alone would not act either.
        slot.state = sittingOut ? "sitting out: the rule trade the AI skipped is still running on paper" : "no signal on the last bar";
        return;
    }
    ruleEntry(slot, ev, closed, signal, at);
}

void AutoTrader::manageOpen(AutoSlot& slot, const Position& pos, bt::Evaluator& ev, const std::vector<Candle>& closed) {
    const size_t i = closed.size() - 1;
    const auto [firstNew, endNew] = bt::barsCompletedAt(ev, i);
    const size_t lastBar = ev.candles().empty() ? 0 : ev.candles().size() - 1;
    bool isLong = pos.size > 0;
    int pd = decimalsOf(slot.ins.tickSizeStr);
    double price = tickers_.count(slot.symbol) ? tickers_[slot.symbol].last : closed[i].c;
    if (!slot.open.active) {
        slot.open = {true, isLong, pos.entry, pos.stopLoss, std::fabs(pos.size), nowSeconds(),
                     cfg_.autoTrade.mode == AutoMode::AiDecides};
        log(slot.symbol + ": found an open " + (isLong ? "long" : "short") + " at " + fmt(pos.entry, pd) +
            ", now managed and scored");
    }
    // A managed position must always have a stop on the exchange.
    if (pos.stopLoss <= 0) {
        double st = 0, tg = 0;
        if (bt::tradeLevels(slot.spec, ev, lastBar, isLong, price, &st, &tg)) {
            ActionResult r = broker_->setStops(slot.symbol, st, pos.takeProfit, slot.ins);
            if (slot.open.initialStop <= 0) slot.open.initialStop = st;
            std::string text = slot.symbol + ": position had NO stop-loss; set one at " + fmt(st, pd) +
                               (r.ok ? " - done" : " - FAILED: " + r.message);
            log(text);
            alert(1, text);
        }
    } else if (cfg_.autoTrade.mode != AutoMode::AiDecides && slot.spec.trail.type != bt::TrailRule::Type::None) {
        double entry = slot.open.entry > 0 ? slot.open.entry : pos.entry;
        double init = slot.open.initialStop > 0 ? slot.open.initialStop : pos.stopLoss;
        double ns = pos.stopLoss;
        for (size_t b = firstNew; b < endNew; ++b) ns = bt::trailStop(slot.spec, ev, b, isLong, entry, init, ns);
        bool better = isLong ? ns > pos.stopLoss : ns < pos.stopLoss;
        bool safe = isLong ? ns < price : ns > price;
        double tick = slot.ins.tickSize > 0 ? slot.ins.tickSize : 0;
        if (better && safe && std::fabs(ns - pos.stopLoss) >= tick) {
            ActionResult r = broker_->setStops(slot.symbol, ns, pos.takeProfit, slot.ins);
            log(slot.symbol + ": " +
                (slot.spec.trail.type == bt::TrailRule::Type::Breakeven ? "stop moved to break-even " : "trailing stop moved ") +
                fmt(pos.stopLoss, pd) + " -> " + fmt(ns, pd) + (r.ok ? "" : " - FAILED: " + r.message));
        }
    }
    if (cfg_.autoTrade.mode == AutoMode::AiDecides) return;  // the AI manages its own exits
    const bt::Group& ex = isLong ? slot.spec.exitLong : slot.spec.exitShort;
    bool exitSignal = false;
    for (size_t b = firstNew; b < endNew && !ex.empty() && !exitSignal; ++b) exitSignal = ev.check(ex, b);
    // Bars held = signal bars completed after the entry signal (as in the backtest).
    int held = 0;
    for (size_t b = ev.candles().size(); b-- > 0 && ev.candles()[b].t > slot.entryBarTime;) ++held;
    bool timeUp = slot.spec.maxBars > 0 && slot.entryBarTime > 0 && held >= slot.spec.maxBars;
    if (exitSignal || timeUp) {
        if (broker_->env() == TradeEnv::Paper) broker_->onPrice(slot.symbol, price);
        ActionResult r = broker_->closePosition(slot.symbol, slot.ins);
        broker_->refresh();
        log(slot.symbol + ": exit " + (isLong ? "long" : "short") + (exitSignal ? " on the exit rule" : " after max bars") +
            (r.ok ? " - done" : " - FAILED: " + r.message));
        if (!r.ok) alert(1, slot.symbol + ": closing the position FAILED: " + r.message);
    }
    slot.state = std::string("in a ") + (isLong ? "long" : "short");
}

std::vector<Candle> AutoTrader::closedHistory(const std::string& symbol, int tfIndex, int bars, size_t least) {
    const Timeframe& tf = kTimeframes[static_cast<size_t>(tfIndex)];
    const std::string key = symbol + "|" + tf.label;
    std::vector<Candle>& h = history_[key];
    // As much history as its backtest used, so indicators, Renko bricks, volume candles and a
    // chart's own record of its calls match the backtest.
    const int want = std::max(1000, bars > 0 ? bars : cfg_.autoTrade.bars);
    int& have = historyWant_[key];
    std::string err;
    if (h.size() < 300 || want > have) {  // too short to know it is all there is: read it afresh
        double& retryAt = historyRetryAt_[key];
        if (monoSeconds() < retryAt) return {};
        auto got = bt::fetchHistory(marketRest_, Category::Linear, symbol, tf, want, &stop_, &err);
        if (got.size() < least) {
            retryAt = monoSeconds() + 60;
            log(symbol + ": could not download " + tf.label + " history (" + (err.empty() ? "too few bars" : err) +
                "), retrying in a minute");
            if (h.size() < least) return {};
        } else {
            h = std::move(got);
            have = want;
        }
    } else {
        for (const auto& k : rest_.klines(Category::Linear, symbol, tf.api, 0, 200, &err)) {
            if (k.t > h.back().t) {
                h.push_back(k);
            } else {
                for (size_t j = h.size(); j-- > 0 && h[j].t >= k.t;)
                    if (h[j].t == k.t) h[j] = k;  // a bar that was still forming last time
            }
        }
        size_t cap = static_cast<size_t>(std::max(have, want)) + 500;
        if (h.size() > cap) h.erase(h.begin(), h.end() - static_cast<std::ptrdiff_t>(cap));
    }
    std::vector<Candle> closed = h;
    while (!closed.empty() && closed.back().t + tf.seconds > nowSeconds()) closed.pop_back();  // forming bar
    const size_t keep = static_cast<size_t>(want) + 500;  // this slot's own window
    if (closed.size() > keep) closed.erase(closed.begin(), closed.end() - static_cast<std::ptrdiff_t>(keep));
    return closed;
}

void AutoTrader::recordOpen(AutoSlot& slot, bool isLong, double fallbackEntry, double stop, bool byAi) {
    OpenTrade o;
    o.active = true;
    o.isLong = isLong;
    o.entry = fallbackEntry;
    o.initialStop = stop;
    o.time = nowSeconds() - 5;
    o.byAi = byAi;
    for (const auto& p : broker_->positionsFor(slot.symbol)) {
        if (p.entry > 0) o.entry = p.entry;
        o.qty = std::fabs(p.size);
    }
    slot.open = o;
}

void AutoTrader::ruleEntry(AutoSlot& slot, bt::Evaluator& ev, const std::vector<Candle>& closed, int signal, size_t signalBar) {
    bool isLong = signal > 0;
    std::string side = isLong ? "long" : "short";
    double scale;
    {
        std::lock_guard lock(mu_);
        if (st_.haltedToday) {
            slot.state = "signal ignored: daily loss limit reached";
            return;
        }
        if (st_.drawdownStop) {
            slot.state = "signal ignored: drawdown stop (reset the high-water mark to trade again)";
            return;
        }
        scale = st_.riskScale;
    }
    double price = tickers_.count(slot.symbol) ? tickers_[slot.symbol].last : closed.back().c;
    double stop = 0, target = 0;
    if (!bt::tradeLevels(slot.spec, ev, signalBar, isLong, price, &stop, &target)) {
        log(slot.symbol + ": " + side + " signal skipped, no valid stop at the current price");
        return;
    }
    RiskLimits lim = limitsNow();
    // A scanned pair's risk follows the sizing and the cap in force now (they can change while it runs);
    // with every coin each trade risks the cap itself.
    const double base = slot.every          ? lim.maxRiskPerTradePct
                        : slot.kellyPct > 0 ? slot.kellyPct * kellyFractionFor(cfg_.autoTrade.sizing)
                                            : slot.riskPct;
    double riskPct = std::min(base, lim.maxRiskPerTradePct) * scale;
    double room = riskRoomPct(isLong);
    if (room <= 0.01) {
        log(slot.symbol + ": " + side + " signal skipped, open risk is at its cap (" + fmt(cfg_.autoTrade.maxTotalRiskPct, 2) +
            "% in total, " + fmt(cfg_.autoTrade.maxSameSideRiskPct, 2) + "% per side)");
        slot.state = "signal skipped: risk cap";
        return;
    }
    riskPct = std::min(riskPct, room);
    std::string why;
    if (cfg_.autoTrade.mode == AutoMode::RulesAiCheck) {
        double factor = 1.0;
        bool approved = aiCheck(slot, closed, isLong, price, stop, target, &factor, &why);
        // Follow the rule trade on paper whatever the AI said, to measure the AI.
        slot.shadows.push_back(makeShadow(isLong, price, stop, target, closed.back().t, approved ? factor : 0.0));
        if (!approved) {
            log(slot.symbol + ": " + side + " signal SKIPPED by " + aiName(cfg_) + ": " + why);
            slot.state = "AI skipped the last signal";
            return;
        }
        riskPct *= std::clamp(factor, 0.0, 1.0);
    }
    Account acct = broker_->account();
    double sizeUsdt = acct.equity * riskPct / 100.0 / std::fabs(price - stop) * price;
    // Use only as much leverage as the position needs (margin = a share of equity).
    double share = acct.equity / std::max(1, slot.every ? everyCoinTrades() : cfg_.autoTrade.pairs);
    int lev = std::clamp(static_cast<int>(std::ceil(sizeUsdt / std::max(1.0, share * 0.9))), 1, std::max(1, lim.maxLeverage));

    AiDecision d;
    d.action = isLong ? AiAction::OpenLong : AiAction::OpenShort;
    d.confidence = 1.0;
    d.sizeUsdt = sizeUsdt;
    d.leverage = lev;
    d.stopLoss = stop;
    d.takeProfit = target;
    RiskContext ctx;
    ctx.price = price;
    ctx.ins = slot.ins;
    ctx.account = acct;
    {
        std::lock_guard lock(mu_);
        ctx.tradesToday = st_.tradesToday;
        ctx.dayStartEquity = st_.dayStartEquity;
    }
    // The Odds chart's calls aim at a near target before a far stop by design (the target comes
    // first about 6 times in 7), so the reward/risk floor meant for the AI's own trades does not apply.
    if (target <= 0 || bt::chartSignalOf(slot.spec) == "odds") lim.minRewardRisk = 0;
    lim.maxRiskPerTradePct = std::max(0.01, riskPct);
    RiskVerdict v = evaluateDecision(d, ctx, lim);
    if (v.haltAutopilot) {
        std::lock_guard lock(mu_);
        st_.haltedToday = true;
    }
    if (v.kind != RiskVerdict::Kind::Open) {
        log(slot.symbol + ": " + side + " signal rejected by the risk limits: " + v.reason);
        return;
    }
    v.order.tag = "auto";
    if (broker_->env() == TradeEnv::Paper) broker_->onPrice(slot.symbol, price);  // simulator needs the current price
    ActionResult r = broker_->placeOrder(v.order, slot.ins);
    broker_->refresh();
    if (r.ok) {
        slot.entryBarTime = closed.back().t;
        ++slot.trades;
        recordOpen(slot, isLong, price, stop, false);
        std::lock_guard lock(mu_);
        ++st_.tradesToday;
    }
    int pd = decimalsOf(slot.ins.tickSizeStr);
    std::string text = slot.symbol + ": " + v.reason + " (risk " + fmt(riskPct, 2) + "% of equity" +
                       (scale < 1 ? ", cut x" + fmt(scale, 2) + " for the drawdown" : "") + ", stop " + fmt(stop, pd) +
                       (target > 0 ? ", target " + fmt(target, pd) : "") + ")" + (why.empty() ? "" : " - AI: " + why) +
                       (r.ok ? " - done" : " - FAILED: " + r.message);
    log(text);
    alert(r.ok ? 0 : 1, text);
    slot.state = r.ok ? "entered a " + side : "order failed";
}

bool AutoTrader::aiCheck(AutoSlot& slot, const std::vector<Candle>& closed, bool isLong, double price, double stop,
                         double target, double* sizeFactor, std::string* reason) {
    MarketSnapshot m = snapshotFor(slot, closed);
    int pd = decimalsOf(slot.ins.tickSizeStr);
    std::string prompt = buildMarketContext(m, 120);
    prompt += "\n## Proposed trade from the backtested rules \"" + slot.spec.name + "\"\n";
    prompt += std::string(isLong ? "LONG" : "SHORT") + " at about " + fmt(price, pd) + ", stop " + fmt(stop, pd) +
              (target > 0 ? ", target " + fmt(target, pd) : ", no fixed target (exit by rule)") + "\n";
    prompt += "Rules: " + bt::describe(slot.spec) + "\n";
    if (!slot.source.plain()) prompt += "Bars: " + slot.source.explanation() + "\n";
    prompt += "Backtest: development " + fmt(slot.train.netPct, 1) + "% over " + std::to_string(slot.train.trades) +
              " trades, untouched holdout " + fmt(slot.test.netPct, 1) + "% over " + std::to_string(slot.test.trades) +
              " trades. Live so far: " + std::to_string(slot.live.trades) + " trades, " + signedR(slot.live.sumR) + ".\n";
    prompt += "\nApprove the trade unless the data or the news gives a concrete reason not to. You may reduce the "
              "size with size_factor (0 to 1).\n";
    ClaudeRequest ai = aiRequest(cfg_);
    ai.systemPrompt =
        "You review trade signals from a backtested rule-based strategy right before they are executed. You see "
        "the chart, the order book, recent trades, news headlines and the proposed trade. Approve by default: the "
        "rules have an edge on paper. Skip or shrink only for a concrete reason, such as threatening news (a "
        "delisting, hack, exchange maintenance, regulatory action), an extreme move that already happened, or a "
        "market clearly unlike the one the rules were tested on. Every decision you make is scored against the "
        "rules alone, so skipping without a real reason costs money. Keep the reasoning to two sentences.";
    ai.jsonSchema =
        R"({"type":"object","properties":{"approve":{"type":"boolean"},"size_factor":{"type":"number"},"reasoning":{"type":"string"}},"required":["approve","size_factor","reasoning"],"additionalProperties":false})";
    ai.prompt = prompt;
    setPhase("asking " + aiName(cfg_) + " about a " + slot.symbol + " signal");
    ClaudeResult res = runAi(ai, &stop_);
    setPhase("trading");
    {
        std::lock_guard lock(mu_);
        st_.aiCost += res.costUsd;
        st_.aiTokens += res.inputTokens + res.outputTokens;
    }
    if (!res.ok || !res.structured.is_object()) {
        *reason = "AI unavailable (" + res.error + "), the rules decide";
        *sizeFactor = 1.0;
        return true;  // the rules stand on their own
    }
    *reason = res.structured.value("reasoning", "");
    *sizeFactor = std::clamp(res.structured.value("size_factor", 1.0), 0.0, 1.0);
    bool ok = res.structured.value("approve", true) && *sizeFactor > 0.05;
    if (!ok) *sizeFactor = 0;
    return ok;
}

void AutoTrader::aiDecide(AutoSlot& slot, const std::vector<Candle>& closed) {
    MarketSnapshot m = snapshotFor(slot, closed);
    AccountSnapshot a;
    a.env = broker_->env();
    a.account = broker_->account();
    for (auto& p : broker_->positionsFor(slot.symbol)) a.position = p;
    for (auto& o : broker_->openOrders())
        if (o.symbol == slot.symbol) a.orders.push_back(o);
    double scale;
    bool noNew;
    {
        std::lock_guard lock(mu_);
        scale = st_.riskScale;
        noNew = st_.haltedToday || st_.drawdownStop;
    }
    noNew = noNew || slot.retiring || slot.paused;
    RiskLimits lim = limitsNow();
    lim.maxRiskPerTradePct =
        std::max(0.01, std::min(lim.maxRiskPerTradePct, std::max(0.05, slot.riskPct)) * std::max(scale, 0.01));
    std::string notes = "Backtested rules for this pair (\"" + slot.spec.name + "\": development " + fmt(slot.train.netPct, 1) +
                        "%, holdout " + fmt(slot.test.netPct, 1) + "%). Use them as your main guide:\n" + bt::describe(slot.spec);
    if (!slot.source.plain()) notes += "\nThese rules read their signals on " + slot.source.label() + ": " + slot.source.explanation();
    if (slot.retiring) notes += "\nThis pair was dropped by the latest scan: do not open new positions, only manage or close.";
    if (noNew && !slot.retiring)
        notes += "\nNo new positions may be opened now (daily loss limit, drawdown stop or a paused pair): only manage or close.";
    else if (scale < 1)
        notes += "\nThe account is in a drawdown: risk per trade is cut to x" + fmt(scale, 2) + ".";
    // The chart autopilot's strategy notes are written for one chart, so they are not used here.
    std::vector<std::string> recent(slot.aiMemory.begin(), slot.aiMemory.end());
    ClaudeRequest ai = aiRequest(cfg_);
    ai.systemPrompt = autopilotSystemPrompt();
    ai.jsonSchema = decisionSchema();
    ai.prompt = buildAutopilotPrompt(m, a, lim, recent, cfg_.claude.candlesInPrompt, notes);
    setPhase("asking " + aiName(cfg_) + " about " + slot.symbol);
    ClaudeResult res = runAi(ai, &stop_);
    setPhase("trading");
    {
        std::lock_guard lock(mu_);
        st_.aiCost += res.costUsd;
        st_.aiTokens += res.inputTokens + res.outputTokens;
    }
    if (!res.ok) {
        log(slot.symbol + ": AI request failed: " + res.error);
        return;
    }
    std::string err;
    auto d = parseDecision(res.structured, &err);
    if (!d) {
        log(slot.symbol + ": unusable AI decision: " + err);
        return;
    }
    bool opening = d->action == AiAction::OpenLong || d->action == AiAction::OpenShort;
    std::string held;
    if (opening && noNew) {
        d->action = AiAction::Hold;
        held = " (no new positions allowed now)";
    } else if (opening) {
        double room = riskRoomPct(d->action == AiAction::OpenLong);
        if (room <= 0.01) {
            d->action = AiAction::Hold;
            held = " (open risk is at its cap)";
        } else {
            lim.maxRiskPerTradePct = std::min(lim.maxRiskPerTradePct, room);
        }
    }
    RiskContext ctx;
    ctx.price = m.ticker.last > 0 ? m.ticker.last : closed.back().c;
    ctx.ins = slot.ins;
    ctx.account = a.account;
    ctx.position = a.position;
    {
        std::lock_guard lock(mu_);
        ctx.tradesToday = st_.tradesToday;
        ctx.dayStartEquity = st_.dayStartEquity;
    }
    RiskVerdict v = evaluateDecision(*d, ctx, lim);
    if (v.haltAutopilot) {
        std::lock_guard lock(mu_);
        st_.haltedToday = true;
    }
    slot.aiMemory.push_back(fmtTime(nowSeconds(), false) + " UTC: " + actionName(d->action) + " (" + fmt(d->confidence, 2) +
                            ") -> " + verdictName(v.kind) + ". " + d->reasoning.substr(0, 200));
    while (slot.aiMemory.size() > 5) slot.aiMemory.pop_front();
    ActionResult r;
    bool acted = true;
    if (broker_->env() == TradeEnv::Paper) broker_->onPrice(slot.symbol, ctx.price);
    switch (v.kind) {
        case RiskVerdict::Kind::Open: {
            OrderRequest o = v.order;
            o.tag = "auto-ai";
            r = broker_->placeOrder(o, slot.ins);
            if (r.ok) {
                ++slot.trades;
                broker_->refresh();
                recordOpen(slot, o.side == Side::Buy, ctx.price, o.stopLoss, true);
                std::lock_guard lock(mu_);
                ++st_.tradesToday;
            }
            break;
        }
        case RiskVerdict::Kind::Close: r = broker_->closePosition(slot.symbol, slot.ins); break;
        case RiskVerdict::Kind::UpdateStops: r = broker_->setStops(slot.symbol, v.stopLoss, v.takeProfit, slot.ins); break;
        default: acted = false; break;
    }
    if (acted) broker_->refresh();
    std::string text = slot.symbol + ": AI " + actionName(d->action) + held + " (confidence " + fmt(d->confidence, 2) + ") -> " +
                       verdictName(v.kind) + ": " + v.reason + (acted ? (r.ok ? " - done" : " - FAILED: " + r.message) : "") +
                       ". " + d->reasoning.substr(0, 160);
    log(text);
    if (acted && v.kind == RiskVerdict::Kind::Open) alert(r.ok ? 0 : 1, text);
    else if (acted && !r.ok) alert(1, text);
    slot.state = std::string("AI: ") + actionName(d->action);
}

// ---- State ------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// The Odds watch
// ---------------------------------------------------------------------------

namespace {

// The Odds strategy as the watch trades it: the chart's own target and stop, and its
// 7-day limit in bars of the timeframe.
bt::Spec watchSpec(int tfIndex) {
    bt::Spec s = bt::libraryStrategy(bt::kOddsStrategy).value_or(bt::Spec{});
    const double sec = kTimeframes[static_cast<size_t>(tfIndex)].seconds;
    s.maxBars = static_cast<int>(std::max(1L, std::lround(odds::Settings{}.maxDays * 86400.0 / sec)));
    s.source = "odds watch";
    return s;
}

// The Gainers trader's trades: bought at a setup, out after `holdHours` hours (1h bars).
bt::Spec gainersSpec(int holdHours) {
    bt::Spec s;
    s.name = "Gainers radar";
    s.maxBars = std::max(1, holdHours);
    s.source = "gainers watch";
    return s;
}

std::string pctText(double v) { return (v >= 0 ? "+" : "") + fmt(v, 1) + "%"; }

// A market's state in the Gainers trader's table, from its reading.
std::string gainersState(const oddswatch::Reading& r, double minChance) {
    if (!r.error.empty()) return r.error;
    if (r.chanceLong < 0) return r.reason.empty() ? "no reading yet" : r.reason;
    if (r.newCall) return "SETUP: +10% chance " + gainers::chanceText(r.chanceLong);
    return "no setup: +10% chance " + gainers::chanceText(r.chanceLong) + " (buys at " + gainers::chanceText(minChance) + ")";
}

// A market's state in the trader's table, from its reading.
std::string watchState(const oddswatch::Reading& r, bool joinOpen) {
    if (!r.error.empty()) return r.error;
    if (r.call.open) {
        std::string made = fmtTime(r.call.madeAt, false).substr(5, 11);
        return "its call " + r.verdict + " (made " + made + " UTC) is open" +
               (joinOpen ? std::string() : "; only new calls are traded (\"Join open calls\" is off)");
    }
    // Its chances are shown beside it (L and S).
    if (r.chanceLong >= 0 && r.chanceShort >= 0) return "no call now";
    return "no call: " + r.reason;
}

// Share of an open call's move (entry to target) that must be left to join it late.
constexpr double kJoinMoveLeft = 0.7;
// The Gainers trader buys a setup of the latest close late (after a start) only within a quarter
// of a day move of that close.
constexpr double kGainersJoinMoves = 0.25;

// Whether an open call is still worth entering at `price`: between its stop and target,
// with most of its move left. `why` says why not.
bool joinable(const oddswatch::CallInfo& c, double price, std::string* why) {
    if (!c.open || c.side == 0 || !(c.entry > 0) || !(price > 0)) {
        *why = "no open call";
        return false;
    }
    const bool isLong = c.side > 0;
    if (isLong ? price >= c.target : price <= c.target) {
        *why = "price already reached its target";
        return false;
    }
    if (isLong ? price <= c.stop : price >= c.stop) {
        *why = "price already passed its stop";
        return false;
    }
    const double move = std::fabs(c.target - c.entry), left = isLong ? c.target - price : price - c.target;
    if (move > 0 && left < kJoinMoveLeft * move) {
        *why = "only " + fmt(left / move * 100.0, 0) + "% of its move is left";
        return false;
    }
    return true;
}

}  // namespace

void AutoTrader::refreshWatch(const OddsWatchSettings& w) {
    if (!w.on) {
        applyWatch(w, {}, {});
        return;
    }
    std::string err;
    auto tickers = rest_.tickers(Category::Linear, &err);
    auto instruments = rest_.instruments(Category::Linear, &err);
    if (instruments.empty() || (w.list.empty() && tickers.empty())) {
        bool first;
        {
            std::lock_guard lock(mu_);
            first = st_.watch != w || st_.watchNote.rfind("could not", 0) != 0;
            st_.watch = w;
            st_.watchNote = "could not look up the markets (" + err + "); trying again in a minute";
        }
        cfg_.autoTrade.watch = w;
        watchRefreshAt_ = nowSeconds() + 60;
        if (first) log("could not look up the markets to watch (" + err + "); trying again every minute");
        return;
    }
    applyWatch(w, tickers, instruments);
}

void AutoTrader::applyWatch(const OddsWatchSettings& w, const std::vector<Ticker>& tickers,
                            const std::vector<Instrument>& instruments) {
    std::string note;
    std::vector<std::string> symbols;
    if (w.on) symbols = oddswatch::pickSymbols(tickers, instruments, w.count, w.list, &note);
    std::map<std::string, const Instrument*> ins;
    for (const auto& i : instruments) ins[i.symbol] = &i;
    const OddsWatchSettings was = cfg_.autoTrade.watch;
    cfg_.autoTrade.watch = w;
    // Look the markets up again once a day: the most traded ones change.
    watchRefreshAt_ = w.on ? nowSeconds() + 86400 : 0;
    const double tfs = kTimeframes[static_cast<size_t>(w.tfIndex)].seconds;
    std::vector<std::string> added, dropped, others;
    {
        std::lock_guard lock(mu_);
        // Markets it no longer watches open no new trades; an open trade is managed until it closes.
        for (auto& s : st_.slots) {
            if (!s.watch || s.retiring) continue;
            if (w.on && std::find(symbols.begin(), symbols.end(), s.symbol) != symbols.end()) continue;
            s.pinned = false;
            s.retiring = true;
            s.state = s.open.active ? "no longer watched; its trade is managed until it closes" : "no longer watched";
            dropped.push_back(s.symbol);
        }
        for (const auto& sym : symbols) {
            auto it = std::find_if(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s) { return s.symbol == sym; });
            if (it != st_.slots.end() && !it->watch) {
                // Saved by an older version beside the Odds watch: left alone.
                others.push_back(sym + " (another strategy holds it)");
                continue;
            }
            const bool isNew = it == st_.slots.end();
            if (isNew) {
                st_.slots.push_back(AutoSlot{});
                it = st_.slots.end() - 1;
                it->symbol = sym;
                added.push_back(sym);
            } else if (it->retiring) {
                added.push_back(sym);
            }
            AutoSlot& s = *it;
            if (ins.count(sym)) s.ins = *ins[sym];
            s.ins.symbol = sym;
            const bool newTf = isNew || s.tfIndex != w.tfIndex || s.retiring;
            s.watch = true;
            s.pinned = true;
            s.retiring = false;
            s.paused = false;  // the Odds and Gainers traders have no watchdog
            s.source = {};
            s.spec = gainers() ? gainersSpec(w.holdHours) : watchSpec(w.tfIndex);
            s.riskPct = w.riskPct;
            s.historyBars = gainers() ? gainers::kHistoryHours : oddswatch::historyBars(w.tfIndex);
            s.verdict = traderName(role_);
            // What is normal: for Odds calls small wins and a loss now and then that costs several of
            // them; for Gainers setups many small losses and a few big runs (measured 0.04 R a trade).
            s.expect = gainers() ? autotrade::Expectation{0.04, 12, 25.0} : autotrade::Expectation{0.03, 3, 6.0};
            // Other exits (or another line for a setup): read its chart again.
            const bool newExits = was.stopMoves != w.stopMoves || was.pauseHours != w.pauseHours || was.minChance != w.minChance;
            const char* reading = gainers() ? "reading its 1h bars" : "reading its Odds chart";
            if (newExits && !newTf && !s.open.active) {
                s.odds.reset();
                s.state = reading;
            }
            if (newTf) {
                s.tfIndex = w.tfIndex;
                s.lastBar = std::floor(nowSeconds() / tfs) * tfs - tfs;  // reads at the next bar close
                s.odds.reset();
                s.state = reading;
            }
        }
        if (!others.empty()) {
            std::string list;
            for (const auto& o : others) list += (list.empty() ? "" : ", ") + o;
            note += (note.empty() ? "" : "; ") + std::string("left out: ") + list;
        }
        st_.watch = w;
        st_.watchNote = note;
        st_.watchOpen = 0;
        for (const auto& s : st_.slots) st_.watchOpen += s.watch && s.open.active;
    }
    joinDirty_ = true;
    const std::string tf = kTimeframes[static_cast<size_t>(w.tfIndex)].label;
    if (w.on && !(was == w && added.empty() && dropped.empty())) {
        std::string list;
        for (const auto& sym : symbols)
            if (std::none_of(others.begin(), others.end(), [&](const std::string& o) { return o.rfind(sym + " ", 0) == 0; }))
                list += (list.empty() ? "" : ", ") + sym;
        const std::string caps = w.capsOn ? "caps: open risk " + fmt(w.maxTotalRiskPct, 2) + "% in total, " + fmt(w.maxSideRiskPct, 2) +
                                                "% on one side, daily loss " + fmt(w.dailyLossPct, 2) + "%"
                                          : "caps OFF";
        if (gainers())
            log("watching on 1h: " + (list.empty() ? std::string("no market to watch") : list) + "; buys when the chance of +10% in 24 h is " +
                gainers::chanceText(w.minChance) + " or more; at most " + std::to_string(w.maxTrades) + " trade" + (w.maxTrades == 1 ? "" : "s") +
                " at once, risk " + fmt(w.riskPct, 2) + "% of equity each, leverage up to " + std::to_string(w.maxLeverage) + "x, stop " +
                fmt(w.stopMoves, 2) + " day moves, " +
                (w.trailMoves > 0 ? "trailing " + fmt(w.trailMoves, 2) + " day moves below the best price" : std::string("no trailing stop")) +
                ", out after " + std::to_string(w.holdHours) + " h, " +
                (w.pauseHours > 0 ? "no second trade on a market within " + fmt(w.pauseHours, 0) + " h" : std::string("no wait between trades")) +
                ", " + caps + (note.empty() ? "" : " (" + note + ")"));
        else
        log("watching on " + tf + ": " + (list.empty() ? std::string("no market to watch") : list) + "; at most " +
            std::to_string(w.maxTrades) + " trade" + (w.maxTrades == 1 ? "" : "s") + " at once, risk " + fmt(w.riskPct, 2) +
            "% of equity each, leverage up to " + std::to_string(w.maxLeverage) + "x, " +
            (w.joinOpen ? "joins open calls" : "new calls only") + ", target " +
            fmt(odds::targetFor(kTimeframes[static_cast<size_t>(w.tfIndex)].seconds), 2) + " and stop " + fmt(w.stopMoves, 2) +
            " day moves (" + odds::stopName(w.stopMoves) + "), " +
            (w.pauseHours > 0 ? "rests " + fmt(w.pauseHours, 0) + " h on a market after a loss" : std::string("no rest after a loss")) +
            ", " + caps + (note.empty() ? "" : " (" + note + ")"));
        if (!was.on) alert(1, std::string(traderName(role_)) + " started: " + std::to_string(symbols.size() - others.size()) + " markets on " + tf +
                                  ", at most " + std::to_string(w.maxTrades) + " trades at once");
    }
    if (!dropped.empty()) {
        std::string list;
        for (const auto& d : dropped) list += (list.empty() ? "" : ", ") + d;
        log(std::string(w.on ? "no longer watches " : "takes no new trades: stopped watching ") + list +
            (gainers() ? " (open trades keep their stop and are managed until they close)"
                       : " (open trades keep their target and stop and are managed until they close)"));
        if (!w.on) alert(1, std::string(traderName(role_)) + " takes no new trades (open trades keep their " +
                                (gainers() ? "stop)" : "target and stop)"));
    }
    saveState();
}

int AutoTrader::openWatchTrades() const {
    // Only its own trades count.
    std::lock_guard lock(mu_);
    int n = 0;
    for (const auto& s : st_.slots) n += s.watch && s.open.active;
    return n;
}

void AutoTrader::handleWatchBar(AutoSlot& slot, const std::vector<Candle>& closed, std::vector<WatchCall>* calls) {
    const auto& w = cfg_.autoTrade.watch;
    oddswatch::Reading rd = gainers() ? oddswatch::readGainers(slot.symbol, closed, w.minChance, w.stopMoves)
                                      : oddswatch::read(slot.symbol, slot.tfIndex, closed, oddsExits());
    slot.odds = rd;
    std::optional<Position> pos;
    for (auto& p : broker_->positionsFor(slot.symbol)) pos = p;
    if (pos && slot.open.active) {
        if (gainers()) manageGainersOpen(slot, *pos, closed);
        else manageWatchOpen(slot, *pos, closed);
        return;
    }
    if (slot.retiring) {
        slot.state = "no longer watched";
        return;
    }
    if (pos) {
        // Not one of its trades (yours, or the Auto Trader's): left alone.
        slot.state = std::string(heldByOther(slot.symbol) ? "another trader has" : "you have") +
                     " a position open on it; no trade here until it closes";
        return;
    }
    if (slot.paused) {
        slot.state = "PAUSED: " + slot.pauseReason;
        return;
    }
    if (slot.restUntil > nowSeconds()) {
        slot.state = (gainers() ? "traded lately; next trade here after " : "resting after a loss until ") +
                     fmtTime(slot.restUntil, false).substr(5, 11) + " UTC" + (gainers() ? " (" + gainersState(rd, w.minChance) + ")" : "");
        return;
    }
    if (!rd.newCall || !rd.error.empty()) {
        slot.state = gainers() ? gainersState(rd, w.minChance) : watchState(rd, cfg_.autoTrade.watch.joinOpen);
        return;
    }
    calls->push_back({slot.symbol, rd.call.side, rd.call.chance, rd.call.target, rd.call.stop, rd.price, rd.barTime});
    slot.state = gainers() ? gainersState(rd, w.minChance) : "new call " + rd.verdict;
}

void AutoTrader::manageWatchOpen(AutoSlot& slot, const Position& pos, const std::vector<Candle>& closed) {
    const bool isLong = pos.size > 0;
    const std::string side = isLong ? "long" : "short";
    const int pd = decimalsOf(slot.ins.tickSizeStr);
    const double price = tickers_.count(slot.symbol) ? tickers_[slot.symbol].last : closed.back().c;
    // Its trade always has a stop: the call's own, or else its stop distance in day moves from here.
    if (pos.stopLoss <= 0) {
        double st = slot.open.initialStop;
        if (!(st > 0) || (isLong ? st >= price : st <= price)) {
            double move = slot.odds && slot.odds->movePct > 0 ? slot.odds->movePct / 100.0 : 0.03;
            const double sm = cfg_.autoTrade.watch.stopMoves;
            st = price * std::exp((isLong ? -sm : sm) * move);
        }
        ActionResult r = broker_->setStops(slot.symbol, st, pos.takeProfit, slot.ins);
        if (slot.open.initialStop <= 0) slot.open.initialStop = st;
        std::string text = slot.symbol + ": its trade had NO stop-loss; set one at " + fmt(st, pd) +
                           (r.ok ? " - done" : " - FAILED: " + r.message);
        log(text);
        alert(1, text);
    }
    // A call that neither came true nor broke within 7 days ends at the close, like the chart's.
    const int maxBars = watchSpec(slot.tfIndex).maxBars;
    int held = 0;
    for (size_t b = closed.size(); b-- > 0 && closed[b].t > slot.entryBarTime;) ++held;
    if (slot.entryBarTime > 0 && held >= maxBars) {
        if (broker_->env() == TradeEnv::Paper) broker_->onPrice(slot.symbol, price);
        ActionResult r = broker_->closePosition(slot.symbol, slot.ins);
        broker_->refresh();
        std::string text = slot.symbol + ": its Odds call ran out of time (7 days without touching its target or stop); " + side +
                           " closed at market" + (r.ok ? " - done" : " - FAILED: " + r.message);
        log(text);
        alert(r.ok ? 0 : 1, text);
        slot.state = r.ok ? "its call ran out of time; closed" : "closing FAILED: " + r.message;
        return;
    }
    slot.state = "in a " + side + ": target " + (pos.takeProfit > 0 ? fmt(pos.takeProfit, pd) : std::string("none")) + ", stop " +
                 fmt(pos.stopLoss > 0 ? pos.stopLoss : slot.open.initialStop, pd);
}

void AutoTrader::manageGainersOpen(AutoSlot& slot, const Position& pos, const std::vector<Candle>& closed) {
    const auto& w = cfg_.autoTrade.watch;
    const bool isLong = pos.size > 0;
    const int pd = decimalsOf(slot.ins.tickSizeStr);
    const double price = tickers_.count(slot.symbol) ? tickers_[slot.symbol].last : closed.back().c;
    const double move = slot.odds && slot.odds->movePct > 0 ? slot.odds->movePct / 100.0 : 0.03;
    double stop = pos.stopLoss > 0 ? pos.stopLoss : slot.open.initialStop;
    if (!(stop > 0) || (isLong ? stop >= price : stop <= price)) {
        // Its trade always has a stop: the first one, or else that distance from here.
        stop = price * std::exp((isLong ? -w.stopMoves : w.stopMoves) * move);
        ActionResult r = broker_->setStops(slot.symbol, stop, 0, slot.ins);
        if (slot.open.initialStop <= 0) slot.open.initialStop = stop;
        std::string text = slot.symbol + ": its trade had NO stop-loss; set one at " + fmt(stop, pd) + (r.ok ? " - done" : " - FAILED: " + r.message);
        log(text);
        alert(1, text);
    }
    // Out after its hours, at market.
    int held = 0;
    double best = isLong ? 0 : 1e300;
    for (size_t b = closed.size(); b-- > 0 && closed[b].t > slot.entryBarTime;) {
        ++held;
        best = isLong ? std::max(best, closed[b].h) : std::min(best, closed[b].l);
    }
    if (slot.entryBarTime > 0 && held >= std::max(1, w.holdHours)) {
        if (broker_->env() == TradeEnv::Paper) broker_->onPrice(slot.symbol, price);
        ActionResult r = broker_->closePosition(slot.symbol, slot.ins);
        broker_->refresh();
        std::string text = slot.symbol + ": its Gainers trade reached " + std::to_string(w.holdHours) + " h; " + (isLong ? "long" : "short") +
                           " closed at market" + (r.ok ? " - done" : " - FAILED: " + r.message);
        log(text);
        alert(r.ok ? 0 : 1, text);
        slot.state = r.ok ? "held " + std::to_string(w.holdHours) + " h; closed" : "closing FAILED: " + r.message;
        return;
    }
    // The trailing stop follows the best price since the entry, never back, at the day move
    // the trade was bought with (its first stop's distance), as measured. Small steps wait.
    double entryMove = move;
    if (slot.open.entry > 0 && slot.open.initialStop > 0 && w.stopMoves > 0) {
        const double m = std::fabs(std::log(slot.open.entry / slot.open.initialStop)) / w.stopMoves;
        if (std::isfinite(m) && m > 0) entryMove = m;
    }
    if (w.trailMoves > 0 && held > 0 && std::isfinite(best) && best > 0) {
        const double trail = best * std::exp((isLong ? -w.trailMoves : w.trailMoves) * entryMove);
        const double step = 0.05 * entryMove;
        const bool better = isLong ? trail > stop * (1 + step) : trail < stop * (1 - step);
        const bool valid = isLong ? trail < price : trail > price;
        if (better && valid) {
            ActionResult r = broker_->setStops(slot.symbol, trail, 0, slot.ins);
            log(slot.symbol + ": trailing stop " + fmt(stop, pd) + " -> " + fmt(trail, pd) + " (" + fmt(w.trailMoves, 2) +
                " day moves below the best price " + fmt(best, pd) + ")" + (r.ok ? "" : " - FAILED: " + r.message));
            if (r.ok) stop = trail;
        }
    }
    slot.state = std::string("in a ") + (isLong ? "long" : "short") + ": stop " + fmt(stop, pd) + " " + pctText((stop / price - 1) * 100) +
                 ", " + std::to_string(std::max(0, w.holdHours - held)) + " h left";
}

void AutoTrader::enterWatchCalls(std::vector<WatchCall> calls) {
    if (calls.empty()) return;
    // New calls before open ones joined late, the most likely first, while there is room.
    std::stable_sort(calls.begin(), calls.end(), [](const WatchCall& a, const WatchCall& b) {
        return a.join != b.join ? !a.join : a.chance > b.chance;
    });
    int open = openWatchTrades();
    for (const auto& k : calls) {
        if (stop_) break;
        if (k.join && open >= std::max(1, cfg_.autoTrade.watch.maxTrades)) break;  // no room: tried again when a trade closes
        AutoSlot slot;
        {
            std::lock_guard lock(mu_);
            auto it = std::find_if(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s) { return s.symbol == k.symbol; });
            if (it == st_.slots.end() || !it->watch || it->retiring || it->open.active) continue;
            slot = *it;
        }
        watchEntry(slot, k, &open);
        std::lock_guard lock(mu_);
        for (auto& s : st_.slots)
            if (s.symbol == k.symbol) s = slot;
    }
    publishClaims();
    std::lock_guard lock(mu_);
    st_.watchOpen = open;
}

void AutoTrader::joinOpenCalls() {
    joinDirty_ = false;
    const auto& w = cfg_.autoTrade.watch;
    // The Gainers trader joins only a setup of the latest close (after a start or a restart), and
    // only while the price is still near that close: the study bought at the close.
    if (!watcher() || !w.on || (!w.joinOpen && !gainers())) return;
    std::vector<WatchCall> calls;
    {
        std::lock_guard lock(mu_);
        for (auto& s : st_.slots) {
            if (!s.watch || s.retiring || s.paused || s.open.active || !s.odds || !s.odds->error.empty()) continue;
            const oddswatch::CallInfo& c = s.odds->call;
            if (!c.open || c.madeAt <= 0 || c.madeAt == s.tradedCallAt) continue;  // a call is traded once
            if (s.restUntil > nowSeconds()) continue;                               // resting after a loss
            const double price = tickers_.count(s.symbol) && tickers_[s.symbol].last > 0 ? tickers_[s.symbol].last : s.odds->price;
            std::string why;
            if (gainers()) {
                const double move = s.odds->movePct / 100.0;
                if (nowSeconds() - (c.madeAt + 3600.0) > 3600.0) continue;  // not the latest close: the next reading decides
                if (std::fabs(std::log(price / s.odds->price)) > kGainersJoinMoves * move) {
                    s.state = gainersState(*s.odds, w.minChance) + "; not bought: price is " + pctText((price / s.odds->price - 1) * 100) +
                              " from the close it was read at";
                    continue;
                }
                if (price <= c.stop) {
                    s.state = gainersState(*s.odds, w.minChance) + "; not bought: price is below its stop";
                    continue;
                }
            } else if (!joinable(c, price, &why)) {
                s.state = watchState(*s.odds, true) + "; not joined: " + why;
                continue;
            }
            WatchCall k{s.symbol, c.side, c.chance, c.target, c.stop, price, c.madeAt};
            // Bought late: its stop is measured from where it is bought, as at the close.
            if (gainers()) k.stop = gainers::stopFor(price, s.odds->movePct, w.stopMoves);
            k.join = true;
            calls.push_back(k);
        }
    }
    enterWatchCalls(std::move(calls));
}

bool AutoTrader::watchEntry(AutoSlot& slot, const WatchCall& k, int* openNow) {
    const bool isLong = k.side > 0;
    const std::string side = isLong ? "long" : "short";
    const std::string what = gainers() ? "Gainers setup (+10% chance " + gainers::chanceText(k.chance) + ")"
                                       : std::string(k.join ? "open " : "") + "Odds call " + odds::callText(k.side, k.chance);
    const int pd = decimalsOf(slot.ins.tickSizeStr);
    const auto& w = cfg_.autoTrade.watch;
    auto skip = [&](const std::string& why) {
        // An open call is tried again later: its reasons are shown, not logged each time.
        if (!k.join) log(slot.symbol + ": " + what + " not traded: " + why);
        slot.state = what + " not traded: " + why;
        return false;
    };
    {
        std::lock_guard lock(mu_);
        if (st_.haltedToday) return skip("the daily loss limit was reached");
    }
    // A new call is made at a close: entering it much later (after a restart) is joining an open call.
    const double tfs = kTimeframes[static_cast<size_t>(slot.tfIndex)].seconds;
    const double late = nowSeconds() - (k.barTime + tfs);
    if (!k.join && late > std::min(tfs * 0.25, 900.0)) {
        joinDirty_ = true;
        return skip("it was made at a close " + fmt(late / 60.0, 0) + " min ago" +
                    (w.joinOpen ? "; it is joined instead if most of its move is left" : ""));
    }
    if (!broker_->positionsFor(slot.symbol).empty())
        return skip(heldByOther(slot.symbol) ? "the Auto Trader has a position open on it" : "a position is already open on it");
    const int maxTrades = std::max(1, w.maxTrades);
    if (*openNow >= maxTrades)
        return skip(std::to_string(*openNow) + " of " + std::to_string(maxTrades) + " trades already open");
    const double price = tickers_.count(slot.symbol) && tickers_[slot.symbol].last > 0 ? tickers_[slot.symbol].last : k.close;
    // The call's own target and stop; price may have moved since.
    if (k.target > 0 && (isLong ? price >= k.target : price <= k.target)) return skip("price already reached its target");
    if (isLong ? price <= k.stop : price >= k.stop) return skip("price already passed its stop");
    RiskLimits lim = limitsNow();
    double riskPct = std::min(slot.riskPct > 0 ? slot.riskPct : w.riskPct, lim.maxRiskPerTradePct);
    const double room = riskRoomPct(isLong);
    if (room <= 0.01)
        return skip("open risk is at its cap (" + fmt(w.maxTotalRiskPct, 2) + "% in total, " + fmt(w.maxSideRiskPct, 2) +
                    "% on one side; turn the caps off to trade past them)");
    const bool cut = room < riskPct;
    riskPct = std::min(riskPct, room);
    Account acct = broker_->account();
    if (!acct.valid || !(acct.equity > 0)) return skip("no account balance to trade with" + (acct.error.empty() ? "" : " (" + acct.error + ")"));
    const double sizeUsdt = acct.equity * riskPct / 100.0 / std::fabs(price - k.stop) * price;
    // Only as much leverage as the position needs (margin = a share of equity per trade).
    const double share = acct.equity / maxTrades;
    const int lev = std::clamp(static_cast<int>(std::ceil(sizeUsdt / std::max(1e-9, share * 0.9))), 1, std::max(1, lim.maxLeverage));
    AiDecision d;
    d.action = isLong ? AiAction::OpenLong : AiAction::OpenShort;
    d.confidence = 1.0;
    d.sizeUsdt = sizeUsdt;
    d.leverage = lev;
    d.stopLoss = k.stop;
    d.takeProfit = k.target;
    RiskContext ctx;
    ctx.price = price;
    ctx.ins = slot.ins;
    ctx.account = acct;
    {
        std::lock_guard lock(mu_);
        ctx.tradesToday = st_.tradesToday;
        ctx.dayStartEquity = st_.dayStartEquity;
    }
    lim.maxRiskPerTradePct = std::max(0.01, riskPct);
    RiskVerdict v = evaluateDecision(d, ctx, lim);
    if (v.haltAutopilot) {
        std::lock_guard lock(mu_);
        st_.haltedToday = true;
    }
    if (v.kind != RiskVerdict::Kind::Open) return skip("the risk check said no: " + v.reason);
    v.order.tag = gainers() ? "gainers" : "odds";
    if (broker_->env() == TradeEnv::Paper) broker_->onPrice(slot.symbol, price);  // the simulator needs the price
    ActionResult r = broker_->placeOrder(v.order, slot.ins);
    broker_->refresh();
    if (r.ok) {
        slot.entryBarTime = k.barTime;  // its 7 days (24 hours) count from the call's close
        slot.tradedCallAt = k.barTime;
        // The Gainers trader: no second trade on this market for a while (the study's spacing).
        if (gainers() && w.pauseHours > 0) slot.restUntil = k.barTime + tfs + w.pauseHours * 3600.0;
        ++slot.trades;
        recordOpen(slot, isLong, price, k.stop, false);
        ++*openNow;
        if (claims_) claims_->add(role_, slot.symbol);
        std::lock_guard lock(mu_);
        ++st_.tradesToday;
    }
    const std::string targetText = k.target > 0 ? "target " + fmt(k.target, pd) + " " + pctText((k.target / price - 1) * 100) + ", "
                                                : std::string(gainers() ? "no target, trailing stop, out after " + std::to_string(w.holdHours) + " h, " : "");
    std::string text = slot.symbol + ": " + what + (k.join ? " joined" : " traded") + ": " + v.reason + " (" + targetText + "stop " + fmt(k.stop, pd) + " " +
                       pctText((k.stop / price - 1) * 100) + ", risk " + fmt(riskPct, 2) + "% of equity" +
                       (cut ? ", cut to fit the caps" : "") + "; " + std::to_string(*openNow) + " of " + std::to_string(maxTrades) +
                       " trades open)" + (r.ok ? " - done" : " - FAILED: " + r.message);
    log(text);
    alert(r.ok ? 0 : 1, text);
    slot.state = r.ok ? "entered a " + side + " on " + what : "order failed: " + r.message;
    return r.ok;
}

void AutoTrader::readUnreadWatch() {
    std::string sym;
    int tfi = 0, bars = 0;
    {
        std::lock_guard lock(mu_);
        for (const auto& s : st_.slots) {
            if (!s.watch || s.retiring || s.odds) continue;
            const std::string key = s.symbol + "|" + kTimeframes[static_cast<size_t>(s.tfIndex)].label;
            auto rt = historyRetryAt_.find(key);
            if (rt != historyRetryAt_.end() && monoSeconds() < rt->second) continue;  // its download failed a moment ago
            sym = s.symbol;
            tfi = s.tfIndex;
            bars = s.historyBars;
            break;
        }
    }
    if (sym.empty()) return;
    auto candles = closedHistory(sym, tfi, bars);
    if (candles.size() < (gainers() ? 100u : 300u)) return;
    const auto& w = cfg_.autoTrade.watch;
    oddswatch::Reading rd = gainers() ? oddswatch::readGainers(sym, candles, w.minChance, w.stopMoves)
                                      : oddswatch::read(sym, tfi, candles, oddsExits());
    std::lock_guard lock(mu_);
    for (auto& s : st_.slots)
        if (s.symbol == sym && s.watch && s.tfIndex == tfi && !s.odds) {
            s.odds = rd;
            if (!s.open.active && !s.paused) s.state = gainers() ? gainersState(rd, w.minChance) : watchState(rd, cfg_.autoTrade.watch.joinOpen);
            joinDirty_ = joinDirty_ || rd.call.open;
        }
}

void AutoTrader::testWatchBars(const std::map<std::string, std::vector<Candle>>& bars) {
    refreshAccount(true);
    std::vector<WatchCall> calls;
    for (const auto& [sym, closed] : bars) {
        AutoSlot slot;
        {
            std::lock_guard lock(mu_);
            auto it = std::find_if(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s) { return s.symbol == sym; });
            if (it == st_.slots.end() || !it->watch) continue;
            slot = *it;
        }
        tickers_[sym].last = closed.back().c;
        if (broker_->env() == TradeEnv::Paper) broker_->onPrice(sym, closed.back().c);
        slot.lastBar = closed.back().t;
        handleWatchBar(slot, closed, &calls);
        std::lock_guard lock(mu_);
        for (auto& s : st_.slots)
            if (s.symbol == sym) s = slot;
    }
    enterWatchCalls(std::move(calls));
}

void AutoTrader::saveState() {
    json j;
    {
        std::lock_guard lock(mu_);
        j = {{"version", 1},
             {"env", static_cast<int>(st_.env)},
             {"savedAt", nowSeconds()},
             {"tfIndex", cfg_.autoTrade.tfIndex},
             {"rules", bt::scanRulesId(cfg_.autoTrade.rules)},
             {"highWater", st_.highWater},
             {"drawdownStop", st_.drawdownStop},
             {"day", day_},
             {"dayStartEquity", st_.dayStartEquity},
             {"tradesToday", st_.tradesToday},
             {"haltedToday", st_.haltedToday},
             {"nextScanAt", st_.nextScanAt},
             {"aiCost", st_.aiCost},
             {"aiValue",
              {{"signals", st_.aiValue.signals},
               {"rulesR", st_.aiValue.rulesR},
               {"withAiR", st_.aiValue.withAiR},
               {"skipped", st_.aiValue.skipped},
               {"aiTrades", st_.aiValue.aiTrades},
               {"aiTradesR", st_.aiValue.aiTradesR}}}};
        json slots = json::array();
        for (const auto& s : st_.slots) {
            json shadows = json::array();
            for (const auto& t : s.shadows) shadows.push_back(autotrade::toJson(t));
            slots.push_back(
                {{"symbol", s.symbol},
                 {"tfIndex", s.tfIndex},
                 {"bars", {{"kind", static_cast<int>(s.source.kind)}, {"box", s.source.renkoBox}, {"volume", s.source.barVolume},
                           {"pulse", s.source.pulseUnit}}},
                 {"ins", insJson(s.ins)},
                 {"spec", bt::toJson(s.spec)},
                 {"source", s.spec.source},
                 {"train", statsJson(s.train)},
                 {"test", statsJson(s.test)},
                 {"verdict", s.verdict},
                 {"expect",
                  {{"avgR", s.expect.avgR}, {"maxLossStreak", s.expect.maxLossStreak}, {"maxDrawdownR", s.expect.maxDrawdownR}}},
                 {"riskPct", s.riskPct},
                 {"kellyPct", s.kellyPct},
                 {"historyBars", s.historyBars},
                 {"every", s.every},
                 {"retiring", s.retiring},
                 {"pinned", s.pinned},
                 {"watch", s.watch},
                 {"lastBar", s.lastBar},
                 {"entryBarTime", s.entryBarTime},
                 {"tradedCallAt", s.tradedCallAt},
                 {"restUntil", s.restUntil},
                 {"trades", s.trades},
                 {"live", autotrade::toJson(s.live)},
                 {"paused", s.paused},
                 {"pauseReason", s.pauseReason},
                 {"open",
                  {{"active", s.open.active},
                   {"isLong", s.open.isLong},
                   {"entry", s.open.entry},
                   {"initialStop", s.open.initialStop},
                   {"qty", s.open.qty},
                   {"time", s.open.time},
                   {"byAi", s.open.byAi}}},
                 {"shadows", shadows}});
        }
        j["slots"] = slots;
    }
    writeFile(statePath(st_.env, role_), j.dump(1));
    lastSave_ = monoSeconds();
}

void AutoTrader::loadState() {
    // Markets of the Odds watch saved by the Auto Trader before the Odds trader was separate.
    if (int moved = role_ == TraderRole::Odds ? migrateWatchSlots(st_.env) : 0; moved > 0)
        log(std::to_string(moved) + " market(s) of the Odds watch moved to the Odds trader, which now trades on its own");
    auto text = readFile(statePath(st_.env, role_));
    if (!text) return;
    json j;
    try {
        j = json::parse(*text);
    } catch (...) {
        log("saved state unreadable, starting fresh");
        return;
    }
    if (j.value("env", -1) != static_cast<int>(st_.env)) return;
    std::vector<AutoSlot> slots;
    std::vector<std::string> notes;
    json saved = j.contains("slots") && j["slots"].is_array() ? j["slots"] : json::array();
    int savedTf = j.value("tfIndex", cfg_.autoTrade.tfIndex);  // files from before each pair had its own timeframe
    if (!saved.empty()) {
        std::string err;
        auto list = rest_.instruments(Category::Linear, &err);
        if (list.empty()) notes.push_back("could not refresh contract details (" + err + "); using the saved ones");
        std::map<std::string, Instrument> ins;
        for (auto& x : list) ins[x.symbol] = x;
        for (const auto& sj : saved) {
            AutoSlot s;
            s.symbol = sj.value("symbol", std::string());
            s.tfIndex = std::clamp(sj.value("tfIndex", savedTf), 0, static_cast<int>(kTimeframes.size()) - 1);
            json bars = sj.value("bars", json::object());
            s.source.kind = static_cast<bt::BarSource::Kind>(std::clamp(bars.value("kind", 0), 0, static_cast<int>(bt::BarSource::Kind::Pulse)));
            s.source.renkoBox = bars.value("box", 0.0);
            s.source.barVolume = bars.value("volume", 0.0);
            s.source.pulseUnit = bars.value("pulse", 0.0);
            if (!s.source.complete()) s.source = {};
            std::string perr;
            json specJson = sj.value("spec", json::object());
            auto spec = bt::parseSpec(specJson, &perr);
            // The Gainers trader's markets have no rules to parse: its radar decides.
            if (!spec && gainers() && sj.value("watch", false)) spec = gainersSpec(cfg_.autoTrade.watch.holdHours);
            if (s.symbol.empty() || !spec) continue;
            if (ins.count(s.symbol)) {
                s.ins = ins[s.symbol];
            } else if (list.empty() && sj.contains("ins")) {
                s.ins = insFrom(s.symbol, sj["ins"]);  // exchange not reachable: use the saved contract details
            } else {
                notes.push_back(s.symbol + " is not listed for trading right now; dropped from the saved pairs");
                continue;
            }
            s.spec = *spec;
            s.spec.source = sj.value("source", std::string("library"));
            s.train = statsFrom(sj.value("train", json::object()));
            s.test = statsFrom(sj.value("test", json::object()));
            s.verdict = sj.value("verdict", std::string());
            json e = sj.value("expect", json::object());
            s.expect = {e.value("avgR", 0.0), e.value("maxLossStreak", 0), e.value("maxDrawdownR", 0.0)};
            s.riskPct = sj.value("riskPct", 0.0);
            s.kellyPct = sj.value("kellyPct", 0.0);
            s.historyBars = sj.value("historyBars", 0);
            s.every = sj.value("every", false);
            s.retiring = sj.value("retiring", false);
            s.pinned = sj.value("pinned", false);
            s.watch = sj.value("watch", false);
            s.lastBar = sj.value("lastBar", 0.0);
            s.entryBarTime = sj.value("entryBarTime", 0.0);
            s.trades = sj.value("trades", 0);
            s.live = autotrade::liveStatsFromJson(sj.value("live", json::object()));
            s.paused = sj.value("paused", false);
            s.pauseReason = sj.value("pauseReason", std::string());
            json o = sj.value("open", json::object());
            s.open = {o.value("active", false), o.value("isLong", true), o.value("entry", 0.0), o.value("initialStop", 0.0),
                      o.value("qty", 0.0),      o.value("time", 0.0),    o.value("byAi", false)};
            for (const auto& t : sj.value("shadows", json::array())) s.shadows.push_back(autotrade::shadowFromJson(t));
            // From before it was saved: an open trade's call is the one it traded.
            s.tradedCallAt = sj.value("tradedCallAt", s.open.active ? s.entryBarTime : 0.0);
            s.restUntil = sj.value("restUntil", 0.0);
            s.state = s.paused ? "PAUSED: " + s.pauseReason
                      : s.watch ? (gainers() ? "restored: reading its 1h bars" : "restored: reading its Odds chart")
                                : "restored, waiting for the next bar";
            slots.push_back(std::move(s));
        }
    }
    long today = static_cast<long>(std::floor(nowSeconds() / 86400.0));
    {
        std::lock_guard lock(mu_);
        st_.highWater = j.value("highWater", 0.0);
        st_.drawdownStop = j.value("drawdownStop", false);
        if (st_.drawdownStop) st_.riskScale = 0;
        st_.aiCost = j.value("aiCost", 0.0);
        json v = j.value("aiValue", json::object());
        st_.aiValue = {v.value("signals", 0), v.value("rulesR", 0.0), v.value("withAiR", 0.0),
                       v.value("skipped", 0), v.value("aiTrades", 0), v.value("aiTradesR", 0.0)};
        if (j.value("day", -1L) == today) {
            day_ = today;
            st_.dayStartEquity = j.value("dayStartEquity", 0.0);
            st_.tradesToday = j.value("tradesToday", 0);
            st_.haltedToday = j.value("haltedToday", false);
        }
        if (!cfg_.autoTrade.scanPairs) {
            // Without scans nothing would ever rotate the scan's pairs: let them wind down.
            int winding = 0;
            for (auto& s : slots)
                if (!s.pinned && !s.retiring) {
                    s.retiring = true;
                    ++winding;
                }
            if (winding > 0)
                notes.push_back(std::to_string(winding) + " pair(s) from an earlier scan wind down (scanning is off): no new "
                                "trades, open positions managed until they close");
        }
        if (!slots.empty()) {
            st_.slots = std::move(slots);
            st_.nextScanAt = j.value("nextScanAt", 0.0);
            st_.restored = true;
            // What it trades was changed while it was off: look for the coins or pairs now, not at the
            // next scan. (Files from before 0.21.0 say nothing, and nothing traded every coin then.)
            const std::string now = bt::scanRulesId(cfg_.autoTrade.rules);
            const std::string was = j.value("rules", cfg_.autoTrade.rules == bt::ScanRules::EveryCoin ? std::string() : now);
            if (!watcher() && cfg_.autoTrade.scanPairs && was != now) {
                st_.nextScanAt = 0;
                notes.push_back(std::string("what it trades was changed to ") + bt::scanRulesName(cfg_.autoTrade.rules) + ": looking now");
            }
        }
    }
    for (const auto& n : notes) log(n);
    publishClaims();
    AutoStatus s = status();
    if (s.restored && watcher()) {
        std::string list;
        int open = 0;
        for (const auto& x : s.slots) {
            list += (list.empty() ? "" : ", ") + x.symbol;
            open += x.open.active;
        }
        log("restored " + std::to_string(s.slots.size()) + " markets from the last run: " + list + "; " + std::to_string(open) +
            " trade" + (open == 1 ? "" : "s") + " open");
    } else if (s.restored) {
        std::string list;
        for (const auto& x : s.slots) list += (list.empty() ? "" : ", ") + x.symbol + (x.paused ? " (paused)" : "");
        log("restored " + std::to_string(s.slots.size()) + " pairs from the last run: " + list + "; next scan " +
            (s.nextScanAt > nowSeconds() ? "at " + fmtTime(s.nextScanAt, true) + " UTC" : "now"));
    }
    if (s.drawdownStop) log("the drawdown stop from the last run is still on: no new trades until you reset the high-water mark");
}

void AutoTrader::reconcile() {
    auto positions = broker_->positions();
    std::vector<std::string> notes;
    {
        std::lock_guard lock(mu_);
        for (auto& s : st_.slots) {
            auto it = std::find_if(positions.begin(), positions.end(), [&](const Position& p) { return p.symbol == s.symbol; });
            if (it == positions.end()) continue;
            if (!s.open.active && (watcher() || heldByOther(s.symbol))) continue;  // not its trade: left alone
            if (!s.open.active) {
                s.open = {true, it->size > 0, it->entry, it->stopLoss, std::fabs(it->size), nowSeconds(),
                          cfg_.autoTrade.mode == AutoMode::AiDecides};
                notes.push_back(s.symbol + ": found an open " + std::string(it->size > 0 ? "long" : "short") +
                                " on the exchange; it is now managed" +
                                (it->stopLoss > 0 ? "" : " (it has NO stop: one is set at the next bar)"));
            } else if ((it->size > 0) != s.open.isLong) {
                s.open = {true, it->size > 0, it->entry, it->stopLoss, std::fabs(it->size), nowSeconds(), s.open.byAi};
                notes.push_back(s.symbol + ": the position on the exchange changed side while the trader was off; tracking the new one");
            }
        }
        for (const auto& p : positions) {
            bool mine = std::any_of(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s) { return s.symbol == p.symbol; });
            if (!watcher() && !mine && !heldByOther(p.symbol) && unmanagedLogged_.insert(p.symbol).second)
                notes.push_back(p.symbol + ": open position not picked by the Auto Trader; left alone");
        }
    }
    for (const auto& n : notes) log(n);
}

void AutoTrader::testHandleBar(AutoSlot& slot, const std::vector<Candle>& closed) {
    refreshAccount(true);
    lastPrices_ = 0;
    pollPrices();
    handleBar(slot, closed);
}

void AutoTrader::loop() {
    const auto& a = cfg_.autoTrade;
    const bool every = a.rules == bt::ScanRules::EveryCoin;
    const std::string tf1 = kTimeframes[static_cast<size_t>(a.tfIndex)].label;
    const std::string what =
        every ? std::string(bt::kHiLoStrategy) + " on " +
                    (a.symbols.empty() ? "each of the " + std::to_string(a.universe) + " most traded coins" : "each of your coins") + " (4h)"
              : (a.rules == bt::ScanRules::All ? (a.allTimeframes ? "each pair on its best timeframe (30m-12h)" : tf1)
                                               : "trend rules" + (a.allTimeframes ? ", each pair on its best timeframe (4h or 1D)" : " on " + tf1)) +
                    ", up to " + std::to_string(a.pairs) + " pairs";
    startedAt_ = nowSeconds();
    finished_ = false;
    if (gainers()) {
        const auto& w = a.watch;
        log(std::string("started on ") + envLabel(broker_->env()) + ": buys the Gainers radar's setups on " +
            (w.list.empty() ? "the " + std::to_string(w.count) + " most traded USDT perpetuals" : std::string("your markets")) +
            " (1h)" + (notify_->enabled() ? ", Telegram alerts on" : ""));
    } else if (watcher()) {
        const auto& w = a.watch;
        log(std::string("started on ") + envLabel(broker_->env()) + ": trades the Odds chart's calls on " +
            (w.list.empty() ? "the " + std::to_string(w.count) + " most traded USDT perpetuals" : std::string("your markets")) + " (" +
            kTimeframes[static_cast<size_t>(w.tfIndex)].label + ")" + (notify_->enabled() ? ", Telegram alerts on" : ""));
    } else if (a.scanPairs) {
        log(std::string("started on ") + envLabel(broker_->env()) + ": " + autoModeName(a.mode) + ", " + what +
            (every && a.mode == AutoMode::Rules ? "" : ", AI: " + aiName(cfg_)) + (notify_->enabled() ? ", Telegram alerts on" : ""));
        alert(1, std::string("Auto Trader started: ") + autoModeName(a.mode) + ", " + what);
    } else {
        log(std::string("started on ") + envLabel(broker_->env()) + ": trading the strategies you pinned (no scanning), " +
            autoModeName(a.mode) + (notify_->enabled() ? ", Telegram alerts on" : ""));
        alert(1, "Auto Trader started: trading your pinned strategies");
    }
    setPhase("reading the saved state and the account");
    loadState();
    refreshAccount(true);
    pollPrices();
    reconcile();
    if (watcher()) {
        // Its markets as set (it may have been told to stop taking trades while it was off).
        bool watching = false;
        {
            std::lock_guard lock(mu_);
            for (const auto& s : st_.slots) watching = watching || (s.watch && !s.retiring);
        }
        if (cfg_.autoTrade.watch.on || watching) refreshWatch(cfg_.autoTrade.watch);
    }
    while (!stop_) {
        applyRequests();
        refreshAccount(false);
        pollPrices();
        trackClosedTrades();
        if (watcher() && cfg_.autoTrade.watch.on && watchRefreshAt_ > 0 && nowSeconds() >= watchRefreshAt_) refreshWatch(cfg_.autoTrade.watch);
        // Scans run beside trading, so open positions are managed during a long scan.
        bool scanning = scanFuture_.valid();
        if (scanning && scanFuture_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            bt::ScanResult r = scanFuture_.get();
            scanning = false;
            if (stop_) break;
            applyScan(std::move(r));
            refreshAccount(true);
        }
        bool needScan;
        {
            std::lock_guard lock(mu_);
            needScan = a.scanPairs && !scanning && ((!st_.scan && !st_.restored) || rescan_ || nowSeconds() >= st_.nextScanAt);
        }
        if (needScan) {
            startScan();
            scanning = true;
        }
        // Daily loss limit: no new entries for the rest of the UTC day (while the caps are on).
        std::string halt;
        {
            std::lock_guard lock(mu_);
            if (capsOn() && !st_.haltedToday && st_.dayStartEquity > 0 && st_.account.valid) {
                double loss = (st_.dayStartEquity - st_.account.equity) / st_.dayStartEquity * 100.0;
                if (loss >= (watcher() ? cfg_.autoTrade.watch.dailyLossPct : cfg_.autopilot.limits.maxDailyLossPct)) {
                    st_.haltedToday = true;
                    halt = "daily loss limit reached (" + fmt(loss, 2) +
                           "%): no new trades until 00:00 UTC; open positions keep their stops";
                }
            }
        }
        if (!halt.empty()) {
            log(halt);
            alert(1, halt);
        }
        // Handle closed bars (each pair on its own timeframe).
        double now = nowSeconds();
        std::vector<std::tuple<std::string, int, int, size_t>> due;  // symbol, timeframe, bars of history, the fewest it needs
        double nextClose = 0;
        std::string nextLabel;
        {
            std::lock_guard lock(mu_);
            for (const auto& s : st_.slots) {
                const Timeframe& stf = kTimeframes[static_cast<size_t>(s.tfIndex)];
                double barStart = std::floor(now / stf.seconds) * stf.seconds;
                if (s.lastBar < barStart - stf.seconds && now - barStart > 3)
                    due.push_back({s.symbol, s.tfIndex, s.historyBars, s.every ? bt::kEveryCoinMinBars : 300});
                if (nextClose == 0 || barStart + stf.seconds < nextClose) {
                    nextClose = barStart + stf.seconds;
                    nextLabel = stf.label;
                }
            }
        }
        std::map<int, std::string> barSummary;  // per timeframe
        std::vector<WatchCall> watchCalls;      // calls the Odds watch's markets made at this close
        std::vector<std::string> watchRead;
        for (const auto& [sym, tfi, histBars, least] : due) {
            if (stop_) break;
            const Timeframe& tf = kTimeframes[static_cast<size_t>(tfi)];
            double lastClosed = std::floor(now / tf.seconds) * tf.seconds - tf.seconds;
            auto candles = closedHistory(sym, tfi, histBars, least);
            if (candles.empty() || candles.back().t < lastClosed) continue;  // exchange not caught up yet
            AutoSlot slot;
            {
                std::lock_guard lock(mu_);
                auto it = std::find_if(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s) { return s.symbol == sym; });
                if (it == st_.slots.end()) continue;
                slot = *it;
            }
            slot.lastBar = candles.back().t;
            if (slot.watch) {
                handleWatchBar(slot, candles, &watchCalls);
                watchRead.push_back(sym);
            } else {
                handleBar(slot, candles);
                std::string& line = barSummary[tfi];
                line += (line.empty() ? "" : "; ") + sym + " " + slot.state;
            }
            // Only this thread changes slots (resume requests wait for applyRequests), so the copy can go back whole.
            std::lock_guard lock(mu_);
            for (auto& s : st_.slots)
                if (s.symbol == sym) s = slot;
        }
        for (const auto& [tfi, line] : barSummary) {
            const Timeframe& tf = kTimeframes[static_cast<size_t>(tfi)];
            double lastClosed = std::floor(now / tf.seconds) * tf.seconds - tf.seconds;
            log(std::string(tf.label) + " bar " + fmtTime(lastClosed, true).substr(11) + " closed: " + line);
        }
        if (!watchRead.empty()) {
            // The most likely calls first, as long as trades are free.
            const size_t made = watchCalls.size();
            enterWatchCalls(std::move(watchCalls));
            joinDirty_ = true;  // the open calls' readings changed
            if (made == 0 && watchRead.size() > 1)
                log("read " + std::to_string(watchRead.size()) + " markets, no new call");
            else if (made == 0)
                log(watchRead.front() + " made no new call");
        }
        readUnreadWatch();
        if (joinDirty_) joinOpenCalls();
        if (!barSummary.empty() || !watchRead.empty()) saveState();
        // Drop retired pairs once they are flat.
        {
            std::vector<std::string> flat;
            {
                std::lock_guard lock(mu_);
                for (const auto& s : st_.slots)
                    if (s.retiring && !s.open.active) flat.push_back(s.symbol);
            }
            for (auto it = flat.begin(); it != flat.end();) it = broker_->positionsFor(*it).empty() ? it + 1 : flat.erase(it);
            if (!flat.empty()) {
                std::lock_guard lock(mu_);
                st_.slots.erase(std::remove_if(st_.slots.begin(), st_.slots.end(),
                                               [&](const AutoSlot& s) {
                                                   return std::find(flat.begin(), flat.end(), s.symbol) != flat.end();
                                               }),
                                st_.slots.end());
            }
        }
        if (watcher()) {
            // Told to stop taking trades and none is left open: it ends.
            bool empty;
            {
                std::lock_guard lock(mu_);
                empty = st_.slots.empty();
            }
            if (!cfg_.autoTrade.watch.on && empty) {
                finished_ = true;
                break;
            }
        }
        {
            std::lock_guard lock(mu_);
            if (watcher()) {
                int markets = 0, open = 0;
                for (const auto& s : st_.slots) {
                    markets += s.watch && !s.retiring;
                    open += s.open.active;
                }
                st_.phase = cfg_.autoTrade.watch.on
                                ? "watching " + std::to_string(markets) + " markets, " + std::to_string(open) + " of " +
                                      std::to_string(cfg_.autoTrade.watch.maxTrades) + " trades open" +
                                      (st_.haltedToday ? "; daily loss limit reached, no new trades today" : "") +
                                      (nextClose > 0 ? "; next bar closes (" + nextLabel + ") in " +
                                                           fmt(std::max(0.0, nextClose - nowSeconds()) / 60.0, 0) + " min"
                                                     : std::string())
                                : "takes no new trades; managing " + std::to_string(open) + " open trade" + (open == 1 ? "" : "s") +
                                      " until " + (open == 1 ? "it closes" : "they close");
            } else if (st_.phase.rfind("asking", 0) != 0) {
                std::string scan = scanning ? "scanning (" + scanStatus_ + ")" : "";
                if (st_.slots.empty())
                    st_.phase = scanning ? scan
                                         : a.scanPairs ? "waiting: no pair to trade until the next scan"
                                                       : "waiting: no strategy to trade (pin one from the AI or the Strategy Lab)";
                else
                    st_.phase = (scanning ? scan + "; meanwhile " : std::string()) + "next bar closes (" + nextLabel + ") in " +
                                fmt(std::max(0.0, nextClose - nowSeconds()) / 60.0, 0) + " min";
            }
        }
        {
            const int open = openWatchTrades();
            const double risk = openRiskPct(0);
            std::lock_guard lock(mu_);
            st_.watchOpen = open;
            st_.openRiskPct = risk;
        }
        publishClaims();
        if (monoSeconds() - lastSave_ > 60) saveState();
        if (!sleepFor(1.0)) break;
    }
    if (scanFuture_.valid()) scanFuture_.wait();  // the scan sees stop_ and ends quickly
    saveState();
    if (finished_) {
        log("stopped: it takes no new trades and none of its trades is open");
        alert(1, std::string(traderName(role_)) + " stopped: no trades left open");
        return;
    }
    if (!announceStop_) {
        log("paused for a restart (open positions keep their stop-loss and take-profit orders)");
        return;
    }
    log("stopped (open positions keep their stop-loss and take-profit orders)");
    alert(1, std::string(traderName(role_)) + " stopped (open positions keep their stops)");
}

}  // namespace cw
