#include "auto/auto_trader.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <nlohmann/json.hpp>

#include "ai/prompt.hpp"
#include "backtest/engine.hpp"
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

bt::ScanSettings scanSettingsFrom(const Config& cfg) {
    const auto& a = cfg.autoTrade;
    bt::ScanSettings s;
    s.tfIndex = a.tfIndex;
    if (a.allTimeframes) s.tfIndices = {4, 5, 6, 7, 8, 9};  // 30m, 1h, 2h, 4h, 6h, 12h
    s.barKinds = {bt::BarSource::Kind::Candles};
    if (a.searchHeikinAshi) s.barKinds.push_back(bt::BarSource::Kind::HeikinAshi);
    if (a.searchRenko) s.barKinds.push_back(bt::BarSource::Kind::Renko);
    if (a.searchVolume) s.barKinds.push_back(bt::BarSource::Kind::Volume);
    if (a.searchPulse) s.barKinds.push_back(bt::BarSource::Kind::Pulse);
    s.searchCompass = a.searchCompass;
    s.searchTide = a.searchTide;
    s.searchProof = a.searchProof;
    s.searchOdds = a.searchOdds;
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
    s.useAi = a.aiInScan;
    s.tailorPairs = a.aiInScan ? a.tailorPairs : 0;
    s.useNews = a.useNews;
    s.cryptoOnly = a.cryptoOnly;
    s.kellyFraction = kellyFractionFor(a.sizing);
    s.maxRiskPct = cfg.autopilot.limits.maxRiskPerTradePct;
    return s;
}

AutoTrader::AutoTrader(std::shared_ptr<Broker> broker, std::string marketRest, Config cfg)
    : broker_(std::move(broker)), marketRest_(std::move(marketRest)), cfg_(std::move(cfg)), rest_(marketRest_) {
    st_.env = broker_->env();
    notify_ = std::make_unique<Notifier>(cfg_.telegramToken, cfg_.alerts.telegramChatId);
    st_.alertsOn = notify_->enabled();
}

AutoTrader::~AutoTrader() { stop(); }

std::string AutoTrader::statePath(TradeEnv env) {
    std::string name = env == TradeEnv::Live ? "live" : env == TradeEnv::Testnet ? "testnet" : env == TradeEnv::Demo ? "demo" : "paper";
    return dataDir() + "/auto_state_" + name + ".json";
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
            alert(1, std::string("Auto Trader stopped by an error: ") + e.what());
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
    logTrade("[auto] " + text);
    appendLine(dataDir() + "/journal.jsonl",
               json({{"stage", "auto-trader"}, {"time", fmtTime(nowSeconds(), false, true)}, {"env", envLabel(st_.env)},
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
            double scale = autotrade::drawdownScale(st_.drawdownPct, at.ddHalfPct, at.ddQuarterPct, at.ddStopPct);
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
    // Position size cap follows the account: a share of equity.
    l.maxPositionUsdt = std::max(0.0, a.equity * cfg_.autoTrade.maxPositionPctEquity / 100.0);
    l.maxTradesPerDay = std::max(l.maxTradesPerDay, cfg_.autoTrade.pairs * 2);
    return l;
}

double AutoTrader::openRiskPct(int side) const {
    double equity;
    std::vector<std::string> mine;
    {
        std::lock_guard lock(mu_);
        equity = st_.account.equity;
        for (const auto& s : st_.slots) mine.push_back(s.symbol);
    }
    if (equity <= 0) return 0;
    double risk = 0;
    for (const auto& p : broker_->positions()) {
        if (std::find(mine.begin(), mine.end(), p.symbol) == mine.end()) continue;
        if (side > 0 && p.size <= 0) continue;
        if (side < 0 && p.size >= 0) continue;
        double stop = p.stopLoss > 0 ? p.stopLoss : p.entry * (p.size > 0 ? 0.9 : 1.1);  // no stop: assume 10%
        // A stop already past the entry locks in profit: no risk left.
        double r = (p.size > 0 ? p.entry - stop : stop - p.entry) * std::fabs(p.size);
        risk += std::max(0.0, r);
    }
    return risk / equity * 100.0;
}

double AutoTrader::riskRoomPct(bool isLong) const {
    double total = cfg_.autoTrade.maxTotalRiskPct - openRiskPct(0);
    double side = cfg_.autoTrade.maxSameSideRiskPct - openRiskPct(isLong ? 1 : -1);
    return std::min(total, side);
}

void AutoTrader::startScan() {
    rescan_ = false;
    {
        std::lock_guard lock(mu_);
        scanStatus_ = "starting";
    }
    log("scanning " + std::string(cfg_.autoTrade.symbols.empty() ? "the " + std::to_string(cfg_.autoTrade.universe) + " most liquid USDT perpetuals"
                                                                 : "your symbols") +
        (cfg_.autoTrade.allTimeframes ? " on every timeframe from 30m to 12h"
                                      : " on " + std::string(kTimeframes[static_cast<size_t>(cfg_.autoTrade.tfIndex)].label)));
    bt::ScanSettings s = scanSettingsFrom(cfg_);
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
                bool newStrategy = slot->spec.name != pr->best.spec.name || slot->tfIndex != pr->tfIndex ||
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
                } else if (slot->paused) {
                    notes.push_back(sym + ": picked again with the same strategy, stays paused (" + slot->pauseReason + ")");
                }
                slot->retiring = false;
                slot->ins = pr->ins;
                slot->spec = pr->best.spec;
                slot->train = pr->best.result.train;
                slot->test = pr->best.result.test;
                slot->verdict = pr->best.result.verdict;
                slot->expect = {pr->best.result.train.avgR, pr->best.result.maxLossStreak, pr->best.result.maxDrawdownR};
                slot->riskPct = pr->riskPct;
            }
            summary = "scan done: ";
            if (r.picks.empty()) summary += "no pair passed validation, nothing to trade until the next scan";
            for (size_t i = 0; i < r.picks.size(); ++i) {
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
    {
        std::lock_guard lock(mu_);
        req.swap(resumeRequests_);
        pins.swap(pinRequests_);
        unpins.swap(unpinRequests_);
    }
    std::vector<std::string> pinNotes;
    if (!pins.empty() || !unpins.empty()) {
        std::lock_guard lock(mu_);
        for (auto& p : pins) {
            auto it = std::find_if(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s) { return s.symbol == p.symbol; });
            if (it != st_.slots.end()) {
                // A position opened by the old strategy stays managed (and scored) by the new one.
                p.open = it->open;
                p.entryBarTime = it->entryBarTime;
                *it = std::move(p);
                pinNotes.push_back(it->symbol + ": now trading your strategy \"" + it->spec.name + "\" (replaces the scan's)");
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
                messages.push_back({-1, sym + ": position closed while the Auto Trader was off; exit price unknown, not scored"});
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
        if (pc.pause && cfg_.autoTrade.watchdog && !slot.paused) {
            slot.paused = true;
            slot.pauseReason = pc.reason;
            slot.state = "PAUSED: " + pc.reason;
            messages.push_back({1, sym + ": PAUSED by the watchdog - " + pc.reason +
                                       ". No new trades on it until you resume it or a scan gives it a new strategy."});
        }
    }
    for (const auto& [kind, text] : messages) {
        log(text);
        if (kind >= 0) alert(kind, text);
    }
    if (!messages.empty()) saveState();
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

std::vector<Candle> AutoTrader::closedHistory(const std::string& symbol, int tfIndex, int bars) {
    const Timeframe& tf = kTimeframes[static_cast<size_t>(tfIndex)];
    const std::string key = symbol + "|" + tf.label;
    std::vector<Candle>& h = history_[key];
    // As much history as its backtest used, so indicators, Renko bricks, volume candles and a
    // chart's own record of its calls match the backtest.
    const int want = std::max(1000, bars > 0 ? bars : cfg_.autoTrade.bars);
    int& have = historyWant_[key];
    std::string err;
    if (h.size() < 300 || want > have) {
        double& retryAt = historyRetryAt_[key];
        if (monoSeconds() < retryAt) return {};
        auto got = bt::fetchHistory(marketRest_, Category::Linear, symbol, tf, want, &stop_, &err);
        if (got.size() < 300) {
            retryAt = monoSeconds() + 60;
            log(symbol + ": could not download " + tf.label + " history (" + (err.empty() ? "too few bars" : err) +
                "), retrying in a minute");
            if (h.size() < 300) return {};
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
    double riskPct = std::min(slot.riskPct, lim.maxRiskPerTradePct) * scale;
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
    double share = acct.equity / std::max(1, cfg_.autoTrade.pairs);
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
    if (target <= 0) lim.minRewardRisk = 0;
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

void AutoTrader::saveState() {
    json j;
    {
        std::lock_guard lock(mu_);
        j = {{"version", 1},
             {"env", static_cast<int>(st_.env)},
             {"savedAt", nowSeconds()},
             {"tfIndex", cfg_.autoTrade.tfIndex},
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
                 {"historyBars", s.historyBars},
                 {"retiring", s.retiring},
                 {"pinned", s.pinned},
                 {"lastBar", s.lastBar},
                 {"entryBarTime", s.entryBarTime},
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
    writeFile(statePath(st_.env), j.dump(1));
    lastSave_ = monoSeconds();
}

void AutoTrader::loadState() {
    auto text = readFile(statePath(st_.env));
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
            s.historyBars = sj.value("historyBars", 0);
            s.retiring = sj.value("retiring", false);
            s.pinned = sj.value("pinned", false);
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
            s.state = s.paused ? "PAUSED: " + s.pauseReason : "restored, waiting for the next bar";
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
        }
    }
    for (const auto& n : notes) log(n);
    AutoStatus s = status();
    if (s.restored) {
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
            if (!mine && unmanagedLogged_.insert(p.symbol).second)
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
    std::string tfText = a.allTimeframes ? "each pair on its best timeframe (30m-12h)"
                                         : std::string(kTimeframes[static_cast<size_t>(a.tfIndex)].label);
    startedAt_ = nowSeconds();
    if (a.scanPairs) {
        log(std::string("started on ") + envLabel(broker_->env()) + ": " + autoModeName(a.mode) + ", " + tfText + ", up to " +
            std::to_string(a.pairs) + " pairs, AI: " + aiName(cfg_) + (notify_->enabled() ? ", Telegram alerts on" : ""));
        alert(1, std::string("Auto Trader started: ") + autoModeName(a.mode) + ", " + tfText + ", up to " +
                     std::to_string(a.pairs) + " pairs");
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
    while (!stop_) {
        applyRequests();
        refreshAccount(false);
        pollPrices();
        trackClosedTrades();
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
        // Daily loss limit: no new entries for the rest of the UTC day.
        std::string halt;
        {
            std::lock_guard lock(mu_);
            if (!st_.haltedToday && st_.dayStartEquity > 0 && st_.account.valid) {
                double loss = (st_.dayStartEquity - st_.account.equity) / st_.dayStartEquity * 100.0;
                if (loss >= cfg_.autopilot.limits.maxDailyLossPct) {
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
        std::vector<std::tuple<std::string, int, int>> due;  // symbol, timeframe, bars of history
        double nextClose = 0;
        std::string nextLabel;
        {
            std::lock_guard lock(mu_);
            for (const auto& s : st_.slots) {
                const Timeframe& stf = kTimeframes[static_cast<size_t>(s.tfIndex)];
                double barStart = std::floor(now / stf.seconds) * stf.seconds;
                if (s.lastBar < barStart - stf.seconds && now - barStart > 3) due.push_back({s.symbol, s.tfIndex, s.historyBars});
                if (nextClose == 0 || barStart + stf.seconds < nextClose) {
                    nextClose = barStart + stf.seconds;
                    nextLabel = stf.label;
                }
            }
        }
        std::map<int, std::string> barSummary;  // per timeframe
        for (const auto& [sym, tfi, histBars] : due) {
            if (stop_) break;
            const Timeframe& tf = kTimeframes[static_cast<size_t>(tfi)];
            double lastClosed = std::floor(now / tf.seconds) * tf.seconds - tf.seconds;
            auto candles = closedHistory(sym, tfi, histBars);
            if (candles.size() < 100 || candles.back().t < lastClosed) continue;  // exchange not caught up yet
            AutoSlot slot;
            {
                std::lock_guard lock(mu_);
                auto it = std::find_if(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s) { return s.symbol == sym; });
                if (it == st_.slots.end()) continue;
                slot = *it;
            }
            slot.lastBar = candles.back().t;
            handleBar(slot, candles);
            std::string& line = barSummary[tfi];
            line += (line.empty() ? "" : "; ") + sym + " " + slot.state;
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
        if (!barSummary.empty()) saveState();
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
        {
            std::lock_guard lock(mu_);
            if (st_.phase.rfind("asking", 0) != 0) {
                std::string scan = scanning ? "scanning (" + scanStatus_ + ")" : "";
                if (st_.slots.empty())
                    st_.phase = scanning ? scan
                                         : a.scanPairs ? "waiting: no pair to trade until the next scan"
                                                       : "waiting: no strategy to trade (pin one from the AI or the Strategy Lab)";
                else
                    st_.phase = (scanning ? scan + "; meanwhile " : std::string()) + "trading - next bar closes (" + nextLabel +
                                ") in " + fmt(std::max(0.0, nextClose - nowSeconds()) / 60.0, 0) + " min";
            }
        }
        if (monoSeconds() - lastSave_ > 60) saveState();
        if (!sleepFor(1.0)) break;
    }
    if (scanFuture_.valid()) scanFuture_.wait();  // the scan sees stop_ and ends quickly
    saveState();
    if (!announceStop_) {
        log("paused for a restart (open positions keep their stop-loss and take-profit orders)");
        return;
    }
    log("stopped (open positions keep their stop-loss and take-profit orders)");
    alert(1, "Auto Trader stopped (open positions keep their stops)");
}

}  // namespace cw
