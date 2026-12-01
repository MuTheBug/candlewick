#include "backtest/runner.hpp"

#include <cmath>
#include <nlohmann/json.hpp>

#include "backtest/engine.hpp"
#include "core/log.hpp"
#include "core/util.hpp"
#include "trading/risk.hpp"

namespace cw::bt {

namespace {
// Closed bars only: the last candle on the chart is still forming.
std::vector<Candle> closedCandles(const MarketData& md) {
    const auto& c = md.candles();
    if (c.size() < 2) return {};
    return {c.begin(), c.end() - 1};
}

// Signal bars completed by the last closed candle: one for ordinary or
// Heikin-Ashi candles, zero or several Renko bricks. Returns [first, end).
std::pair<size_t, size_t> newBars(const Evaluator& ev, size_t lastReal) {
    size_t n = ev.candles().size(), first = n;
    while (first > 0 && ev.realIndex(first - 1) == lastReal) --first;
    return {first, n};
}
}  // namespace

double Runner::closedBar(const MarketData& md) const {
    const auto& c = md.candles();
    double fromSeries = c.size() >= 2 ? c[c.size() - 2].t : 0;
    return std::max(md.lastClosedBarTime(), fromSeries);
}

void Runner::note(const std::string& text) {
    log_.push_back(fmtTime(nowSeconds(), true, true).substr(11) + "  " + text);
    while (log_.size() > 200) log_.pop_front();
    logTrade("[strategy] " + text);
    nlohmann::json j = {{"stage", "strategy-runner"},
                        {"time", fmtTime(nowSeconds(), false, true)},
                        {"strategy", spec_.name},
                        {"symbol", symbol_},
                        {"event", text}};
    appendLine(dataDir() + "/journal.jsonl", j.dump());
}

int Runner::signalNow(const Spec& spec, const MarketData& md, const BarSource& source) {
    auto c = closedCandles(md);
    if (c.size() < 50) return 0;
    SignalSeries sig = source.plain() ? SignalSeries{} : makeSignalSeries(c, source);
    Evaluator ev = source.plain() ? Evaluator(c) : Evaluator(sig.bars, c, sig.realIndex);
    auto [first, end] = newBars(ev, c.size() - 1);
    int signal = 0;
    for (size_t b = first; b < end; ++b) {
        if (spec.allowLong && ev.check(spec.entryLong, b)) signal = 1;
        else if (spec.allowShort && ev.check(spec.entryShort, b)) signal = -1;
    }
    return signal;
}

void Runner::start(const Spec& spec, const MarketData& md, double equity, bool enterNowIfSignal, const BarSource& source) {
    spec_ = spec;
    source_ = source;
    symbol_ = md.symbol();
    cat_ = md.category();
    tf_ = md.tfIndex();
    lastBar_ = closedBar(md);
    checkNow_ = enterNowIfSignal;
    running_ = true;
    busy_ = false;
    long today = static_cast<long>(std::floor(nowSeconds() / 86400.0));
    if (today != day_) {
        day_ = today;
        tradesToday_ = 0;
        dayStartEquity_ = equity;
    }
    if (dayStartEquity_ <= 0) dayStartEquity_ = equity;
    status_ = "waiting for the next bar to close";
    note("started \"" + spec.name + "\" on " + symbol_ + " " + kTimeframes[static_cast<size_t>(tf_)].label +
         (source.plain() ? "" : ", signals on " + source.label()));
}

void Runner::stop(const std::string& reason) {
    if (!running_) return;
    running_ = false;
    status_ = "off" + (reason.empty() ? std::string() : " - " + reason);
    note("stopped" + (reason.empty() ? std::string() : ": " + reason));
}

void Runner::tick(Inputs in) {
    if (!running_) return;
    if (in.md.symbol() != symbol_ || in.md.tfIndex() != tf_ || in.md.category() != cat_) {
        stop("chart symbol or timeframe changed");
        return;
    }
    long today = static_cast<long>(std::floor(nowSeconds() / 86400.0));
    if (today != day_) {
        day_ = today;
        tradesToday_ = 0;
        Account a = in.broker->account();
        dayStartEquity_ = a.valid ? a.equity : 0;
    }
    double bar = closedBar(in.md);
    bool newBar = bar > lastBar_;
    if (!newBar && !checkNow_) return;
    if (busy_) return;  // wait for the previous order to finish
    const Instrument* ins = in.md.currentInstrument();
    auto candles = closedCandles(in.md);
    if (!ins || candles.size() < 50 || !in.broker->account().valid) {
        status_ = "waiting for market and account data";
        return;
    }
    lastBar_ = bar;
    checkNow_ = false;

    // Signals on the bars the strategy was backtested on; orders at market prices.
    SignalSeries sig = source_.plain() ? SignalSeries{} : makeSignalSeries(candles, source_);
    Evaluator ev = source_.plain() ? Evaluator(candles) : Evaluator(sig.bars, candles, sig.realIndex);
    const size_t i = candles.size() - 1;
    const auto [firstNew, endNew] = newBars(ev, i);
    const bool anyNew = firstNew < endNew;
    std::optional<Position> pos;
    for (auto& p : in.broker->positionsFor(symbol_)) pos = p;

    auto exec = [this, &in, ins](std::function<ActionResult(Broker&, const Instrument&)> action, std::string what) {
        busy_ = true;
        auto broker = in.broker;
        Instrument insCopy = *ins;
        in.exec.post([this, broker, insCopy, action, what] {
            ActionResult r = action(*broker, insCopy);
            broker->refresh();
            postToMain([this, r, what] {
                busy_ = false;
                note(what + (r.ok ? " -> done: " : " -> FAILED: ") + r.message);
            });
        });
    };

    if (pos) {
        bool isLong = pos->size > 0;
        const Group& ex = isLong ? spec_.exitLong : spec_.exitShort;
        bool exitSignal = false;
        for (size_t b = firstNew; b < endNew && !ex.empty() && !exitSignal; ++b) exitSignal = ev.check(ex, b);
        // Bars held = signal bars completed after the entry signal (as in the backtest).
        int held = 0;
        for (size_t b = ev.candles().size(); b-- > 0 && ev.candles()[b].t > entryBarTime_;) ++held;
        bool timeUp = spec_.maxBars > 0 && entryBarTime_ > 0 && held >= spec_.maxBars;
        if (exitSignal || timeUp) {
            std::string sym = symbol_;
            exec([sym](Broker& b, const Instrument& ins) { return b.closePosition(sym, ins); },
                 std::string("exit ") + (isLong ? "long" : "short") + (exitSignal ? " on the exit rule" : " after max bars"));
            status_ = "closing position";
        } else {
            status_ = std::string("in a ") + (isLong ? "long" : "short") + " - stop and target are on the exchange";
            // Trailing / break-even: move the stop on the exchange after the close.
            if (spec_.trail.type != TrailRule::Type::None && pos->stopLoss > 0 && anyNew) {
                double entry = entryPrice_ > 0 ? entryPrice_ : pos->entry;
                double init = initialStop_ > 0 ? initialStop_ : pos->stopLoss;
                double ns = pos->stopLoss;
                for (size_t b = firstNew; b < endNew; ++b) ns = trailStop(spec_, ev, b, isLong, entry, init, ns);
                double price = in.md.ticker().last > 0 ? in.md.ticker().last : candles[i].c;
                bool better = isLong ? ns > pos->stopLoss : ns < pos->stopLoss;
                bool safe = isLong ? ns < price : ns > price;
                if (better && safe && std::fabs(ns - pos->stopLoss) >= ins->tickSize) {
                    std::string sym = symbol_;
                    double tp = pos->takeProfit;
                    exec([sym, ns, tp](Broker& b, const Instrument& ins2) { return b.setStops(sym, ns, tp, ins2); },
                         "move the stop to " + fmt(ns, decimalsOf(ins->tickSizeStr)));
                    status_ = "moving the trailing stop";
                }
            }
        }
        return;
    }

    if (!anyNew) {
        status_ = "no new " + std::string(source_.kind == BarSource::Kind::Renko ? "brick" : "bar") + " on the last candle - waiting";
        return;
    }
    int signal = 0;
    size_t signalBar = endNew - 1;
    for (size_t b = firstNew; b < endNew; ++b) {
        int s = 0;
        if (spec_.allowLong && ev.check(spec_.entryLong, b)) s = 1;
        else if (spec_.allowShort && ev.check(spec_.entryShort, b)) s = -1;
        if (s != 0) {
            signal = s;
            signalBar = b;
        }
    }
    if (signal == 0) {
        status_ = "no signal on the last closed bar - waiting";
        return;
    }
    bool isLong = signal > 0;
    double price = in.md.lastPrice();
    double stopPx = 0, target = 0;
    if (!tradeLevels(spec_, ev, signalBar, isLong, price, &stopPx, &target)) {
        note(std::string(isLong ? "long" : "short") + " signal skipped: no valid stop for the current price");
        return;
    }
    Account acct = in.broker->account();
    const RiskLimits& lim = in.cfg.autopilot.limits;
    double riskPct = std::min(spec_.riskPct, lim.maxRiskPerTradePct);
    double sizeUsdt = acct.equity * riskPct / 100.0 / std::fabs(price - stopPx) * price;

    AiDecision d;
    d.action = isLong ? AiAction::OpenLong : AiAction::OpenShort;
    d.confidence = 1.0;  // rule-based: the signal either fired or it did not
    d.sizeUsdt = sizeUsdt;
    d.leverage = lim.maxLeverage;
    d.stopLoss = stopPx;
    d.takeProfit = target;
    RiskContext ctx;
    ctx.price = price;
    ctx.ins = *ins;
    ctx.account = acct;
    ctx.tradesToday = tradesToday_;
    ctx.dayStartEquity = dayStartEquity_;
    RiskLimits relaxed = lim;
    relaxed.minRewardRisk = target > 0 ? lim.minRewardRisk : 0;  // exit-rule strategies have no fixed target
    RiskVerdict v = evaluateDecision(d, ctx, relaxed);
    if (v.haltAutopilot) {
        stop(v.reason);
        return;
    }
    if (v.kind != RiskVerdict::Kind::Open) {
        note(std::string(isLong ? "long" : "short") + " signal rejected by risk limits: " + v.reason);
        status_ = "signal rejected by risk limits";
        return;
    }
    ++tradesToday_;
    entryBarTime_ = candles[i].t;
    entryPrice_ = price;
    initialStop_ = stopPx;
    OrderRequest order = v.order;
    order.tag = "strategy";
    exec([order](Broker& b, const Instrument& ins) { return b.placeOrder(order, ins); },
         std::string(isLong ? "LONG " : "SHORT ") + v.reason);
    status_ = "entering a trade";
}

}  // namespace cw::bt
