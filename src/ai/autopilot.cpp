#include "ai/autopilot.hpp"

#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>

#include "ai/prompt.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

using json = nlohmann::json;

double Autopilot::closedBar(const MarketData& md) const {
    const auto& c = md.candles();
    double fromSeries = c.size() >= 2 ? c[c.size() - 2].t : 0;
    return std::max(md.lastClosedBarTime(), fromSeries);
}

void Autopilot::enable(const MarketData& md, double equity) {
    enabled_ = true;
    symbol_ = md.symbol();
    cat_ = md.category();
    tf_ = md.tfIndex();
    lastBarHandled_ = closedBar(md);
    lastRunAt_ = monoSeconds();
    consecutiveErrors_ = 0;
    haltReason_.clear();
    long today = static_cast<long>(std::floor(nowSeconds() / 86400.0));
    if (today != day_) {
        day_ = today;
        tradesToday_ = 0;
        dayStartEquity_ = equity;
    }
    if (dayStartEquity_ <= 0) dayStartEquity_ = equity;
    status_ = "armed - waiting for the next run";
    logAI("autopilot ON for " + symbol_ + " " + kTimeframes[static_cast<size_t>(tf_)].label);
}

void Autopilot::disable(const std::string& reason) {
    if (!enabled_) return;
    enabled_ = false;
    claude_.cancel();
    haltReason_ = reason;
    status_ = "off" + (reason.empty() ? std::string() : " - " + reason);
    logAI("autopilot OFF" + (reason.empty() ? std::string() : ": " + reason));
}

double Autopilot::secondsUntilNext(const Config& cfg) const {
    if (!enabled_ || cfg.autopilot.cadence == Cadence::OnCandleClose) return -1;
    return std::max(0.0, lastRunAt_ + cfg.autopilot.everyMinutes * 60.0 - monoSeconds());
}

AutopilotEvent* Autopilot::find(long seq) {
    for (auto& e : events_)
        if (e.seq == seq) return &e;
    return nullptr;
}

void Autopilot::journal(const AutopilotEvent& e, const char* stage) const {
    json j = {{"stage", stage},
              {"time", fmtTime(e.time, false, true)},
              {"env", envLabel(e.env)},
              {"symbol", e.symbol},
              {"timeframe", e.timeframe},
              {"verdict", e.verdict},
              {"execution", e.execution},
              {"error", e.error},
              {"cost_usd", e.costUsd}};
    if (e.hasDecision) {
        j["decision"] = {{"action", actionName(e.decision.action)},
                         {"confidence", e.decision.confidence},
                         {"size_usdt", e.decision.sizeUsdt},
                         {"leverage", e.decision.leverage},
                         {"stop_loss", e.decision.stopLoss},
                         {"take_profit", e.decision.takeProfit},
                         {"reasoning", e.decision.reasoning}};
    }
    appendLine(dataDir() + "/journal.jsonl", j.dump());
}

void Autopilot::tick(Inputs in) {
    // Collect a finished request even if the autopilot was switched off meanwhile.
    if (auto res = claude_.take()) {
        if (enabled_) handleResult(in, std::move(*res));
        else if (AutopilotEvent* e = find(pendingSeq_)) e->error = "discarded (autopilot was switched off)";
    }
    if (!enabled_) return;

    long today = static_cast<long>(std::floor(nowSeconds() / 86400.0));
    if (today != day_) {
        day_ = today;
        tradesToday_ = 0;
        Account a = in.broker->account();
        dayStartEquity_ = a.valid ? a.equity : 0;
    }

    if (in.md.symbol() != symbol_ || in.md.tfIndex() != tf_ || in.md.category() != cat_) {
        disable("chart symbol or timeframe changed");
        return;
    }
    if (claude_.busy()) {
        status_ = "asking Claude... " + fmt(claude_.elapsed(), 0) + " s";
        return;
    }

    bool due = runNow_;
    if (!due) {
        if (in.cfg.autopilot.cadence == Cadence::OnCandleClose) {
            due = closedBar(in.md) > lastBarHandled_;
            if (!due) status_ = "waiting for the " + std::string(kTimeframes[static_cast<size_t>(tf_)].label) +
                                " candle to close";
        } else {
            double wait = secondsUntilNext(in.cfg);
            due = wait <= 0;
            if (!due) status_ = "next run in " + fmt(wait / 60.0, 1) + " min";
        }
    }
    if (!due) return;

    if (in.md.candles().size() < 60 || !in.md.currentInstrument()) {
        status_ = "waiting for market data";
        return;
    }
    if (!in.broker->account().valid) {
        status_ = "waiting for account data";
        return;
    }
    runNow_ = false;
    launch(in);
}

void Autopilot::launch(Inputs& in) {
    lastBarHandled_ = closedBar(in.md);
    lastRunAt_ = monoSeconds();

    MarketSnapshot m;
    m.category = in.md.category();
    m.symbol = in.md.symbol();
    m.tf = in.md.timeframe();
    m.candles = in.md.candles();
    m.ticker = in.md.ticker();
    m.ins = *in.md.currentInstrument();
    m.chartIndicators = in.cfg.chart.indicators;
    m.bids = in.md.bids(25);
    m.asks = in.md.asks(25);
    const auto& tr = in.md.trades();
    m.trades.assign(tr.begin(), tr.begin() + static_cast<long>(std::min<size_t>(tr.size(), 200)));

    AccountSnapshot a;
    a.env = in.broker->env();
    a.account = in.broker->account();
    for (auto& p : in.broker->positionsFor(symbol_)) a.position = p;
    for (auto& o : in.broker->openOrders())
        if (o.symbol == symbol_) a.orders.push_back(o);

    std::vector<std::string> recent;
    int taken = 0;
    for (auto it = events_.rbegin(); it != events_.rend() && taken < 5; ++it) {
        if (!it->hasDecision) continue;
        std::string r = it->decision.reasoning.substr(0, 240);
        recent.insert(recent.begin(), fmtTime(it->time, false) + " UTC: " + actionName(it->decision.action) +
                                          " (confidence " + fmt(it->decision.confidence, 2) + ") -> " + it->verdict +
                                          (it->execution.empty() ? "" : "; " + it->execution) + ". Reasoning: " + r);
        ++taken;
    }

    ClaudeRequest req;
    req.cliPath = in.cfg.claude.cliPath;
    req.model = in.cfg.claude.model;
    req.effort = in.cfg.claude.effort;
    req.timeoutSec = in.cfg.claude.timeoutSec;
    req.maxBudgetUsd = in.cfg.claude.maxBudgetUsd;
    req.systemPrompt = autopilotSystemPrompt();
    req.jsonSchema = decisionSchema();
    req.prompt = buildAutopilotPrompt(m, a, in.cfg.autopilot.limits, recent, in.cfg.claude.candlesInPrompt,
                                      in.cfg.claude.extraInstructions);

    AutopilotEvent e;
    e.seq = nextSeq_++;
    e.time = nowSeconds();
    e.symbol = symbol_;
    e.timeframe = m.tf.label;
    e.env = a.env;
    e.verdict = "waiting for Claude";
    events_.push_back(e);
    while (events_.size() > 200) events_.pop_front();
    pendingSeq_ = e.seq;

    claude_.start(std::move(req));
    status_ = "asking Claude...";
    logAI("autopilot: asking Claude about " + symbol_ + " " + m.tf.label);
}

void Autopilot::handleResult(Inputs& in, ClaudeResult res) {
    AutopilotEvent* e = find(pendingSeq_);
    if (!e) return;
    e->costUsd = res.costUsd;
    e->seconds = res.durationSec;
    cost_ += res.costUsd;

    if (!res.ok) {
        e->error = res.error;
        e->verdict = "no decision";
        journal(*e, "error");
        logError("autopilot: " + res.error);
        if (++consecutiveErrors_ >= 3) disable("Claude failed 3 times in a row");
        return;
    }
    std::string perr;
    auto d = parseDecision(res.structured, &perr);
    if (!d) {
        e->error = "unusable decision: " + perr;
        e->verdict = "no decision";
        journal(*e, "error");
        if (++consecutiveErrors_ >= 3) disable("Claude failed 3 times in a row");
        return;
    }
    consecutiveErrors_ = 0;
    e->hasDecision = true;
    e->decision = *d;

    const Instrument* ins = in.md.currentInstrument();
    if (!ins) {
        e->verdict = "rejected: instrument data unavailable";
        journal(*e, "decision");
        return;
    }
    RiskContext ctx;
    ctx.price = in.md.lastPrice();
    ctx.ins = *ins;
    ctx.account = in.broker->account();
    for (auto& p : in.broker->positionsFor(symbol_)) ctx.position = p;
    ctx.tradesToday = tradesToday_;
    ctx.dayStartEquity = dayStartEquity_;

    RiskVerdict v = evaluateDecision(*d, ctx, in.cfg.autopilot.limits);
    e->verdict = std::string(verdictName(v.kind)) + ": " + v.reason;
    logAI("autopilot decision " + std::string(actionName(d->action)) + " (" + fmt(d->confidence, 2) + ") -> " +
          e->verdict);
    journal(*e, "decision");
    if (v.haltAutopilot) disable(v.reason);

    using K = RiskVerdict::Kind;
    if (v.kind == K::NoOp || v.kind == K::Rejected) return;

    long seq = e->seq;
    auto broker = in.broker;
    Instrument insCopy = *ins;
    std::string sym = symbol_;
    if (v.kind == K::Open) ++tradesToday_;  // count on submission so retries cannot exceed the cap
    e->execution = "sending...";
    in.exec.post([this, broker, v, insCopy, sym, seq] {
        ActionResult r;
        switch (v.kind) {
            case K::Open: r = broker->placeOrder(v.order, insCopy); break;
            case K::Close: r = broker->closePosition(sym, insCopy); break;
            case K::UpdateStops: r = broker->setStops(sym, v.stopLoss, v.takeProfit, insCopy); break;
            default: break;
        }
        broker->refresh();
        postToMain([this, r, seq, v] {
            AutopilotEvent* ev = find(seq);
            if (!ev) return;
            ev->execution = (r.ok ? "done: " : "FAILED: ") + r.message;
            if (!r.ok && v.kind == RiskVerdict::Kind::Open && tradesToday_ > 0) --tradesToday_;
            journal(*ev, "execution");
        });
    });
}

}  // namespace cw
