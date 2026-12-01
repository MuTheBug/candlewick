#include "auto/auto_trader.hpp"

#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>

#include "ai/prompt.hpp"
#include "backtest/engine.hpp"
#include "core/log.hpp"
#include "core/util.hpp"
#include "news/news.hpp"
#include "trading/risk.hpp"

namespace cw {

using json = nlohmann::json;

AutoTrader::AutoTrader(std::shared_ptr<Broker> broker, std::string marketRest, Config cfg)
    : broker_(std::move(broker)), marketRest_(std::move(marketRest)), cfg_(std::move(cfg)), rest_(marketRest_) {
    st_.env = broker_->env();
}

AutoTrader::~AutoTrader() { stop(); }

void AutoTrader::start() {
    if (running_) return;
    stop_ = false;
    running_ = true;
    th_ = std::thread([this] {
        try {
            loop();
        } catch (const std::exception& e) {
            log(std::string("stopped by an error: ") + e.what());
        }
        running_ = false;
        setPhase("stopped");
    });
}

void AutoTrader::stop() {
    stop_ = true;
    if (th_.joinable()) th_.join();
    running_ = false;
}

AutoStatus AutoTrader::status() const {
    std::lock_guard lock(mu_);
    AutoStatus s = st_;
    s.running = running_;
    return s;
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
    std::lock_guard lock(mu_);
    st_.account = a;
    if (today != day_ && a.valid) {
        day_ = today;
        st_.tradesToday = 0;
        st_.haltedToday = false;
        st_.dayStartEquity = a.equity;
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

double AutoTrader::openRiskPct() const {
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
        double stop = p.stopLoss > 0 ? p.stopLoss : p.entry * (p.size > 0 ? 0.9 : 1.1);  // no stop: assume 10%
        risk += std::fabs(p.entry - stop) * std::fabs(p.size);
    }
    return risk / equity * 100.0;
}

void AutoTrader::runScanNow() {
    rescan_ = false;
    setPhase("scanning the market");
    log("scanning " + std::string(cfg_.autoTrade.symbols.empty() ? "the " + std::to_string(cfg_.autoTrade.universe) + " most liquid USDT perpetuals"
                                                                 : "your symbols") +
        " on " + kTimeframes[static_cast<size_t>(cfg_.autoTrade.tfIndex)].label);
    bt::ScanSettings s;
    const auto& a = cfg_.autoTrade;
    s.tfIndex = a.tfIndex;
    s.bars = a.bars;
    s.universe = a.universe;
    s.minTurnoverMillions = a.minTurnoverMillions;
    for (size_t p = 0, q; p < a.symbols.size(); p = q + 1) {
        q = a.symbols.find_first_of(", ", p);
        if (q == std::string::npos) q = a.symbols.size();
        std::string sym = toUpper(trim(a.symbols.substr(p, q - p)));
        if (!sym.empty()) s.symbols.push_back(sym);
    }
    s.picks = a.pairs;
    s.useAi = a.aiInScan;
    s.useNews = a.useNews;
    s.cryptoOnly = a.cryptoOnly;
    s.kellyFraction = kellyFractionFor(a.sizing);
    s.maxRiskPct = cfg_.autopilot.limits.maxRiskPerTradePct;
    bt::ScanResult r = bt::runScan(marketRest_, s, aiRequest(cfg_), aiName(cfg_), &stop_,
                                   [this](const std::string& st, float) { setPhase("scan: " + st); });
    if (stop_) return;
    std::lock_guard lock(mu_);
    st_.aiCost += r.aiCost;
    st_.aiTokens += r.aiTokens;
    st_.nextScanAt = nowSeconds() + a.rescanHours * 3600.0;
    if (!r.error.empty()) {
        st_.log.push_back(fmtTime(nowSeconds(), true, true) + "  scan failed: " + r.error + " (retry in 30 min)");
        st_.nextScanAt = nowSeconds() + 1800;
        st_.scan = std::move(r);
        return;
    }
    // Rotate: keep slots that are still picked, retire the others, add new picks.
    for (auto& slot : st_.slots) slot.retiring = std::find(r.picks.begin(), r.picks.end(), slot.symbol) == r.picks.end();
    for (const auto& sym : r.picks) {
        const bt::PairResult* pr = r.find(sym);
        if (!pr) continue;
        auto it = std::find_if(st_.slots.begin(), st_.slots.end(), [&](const AutoSlot& s2) { return s2.symbol == sym; });
        AutoSlot* slot = nullptr;
        if (it == st_.slots.end()) {
            st_.slots.push_back(AutoSlot{});
            slot = &st_.slots.back();
            slot->symbol = sym;
            // Start with the next bar close, like the backtest (signal on close, fill at the next open).
            double tfs = kTimeframes[static_cast<size_t>(a.tfIndex)].seconds;
            slot->lastBar = std::floor(nowSeconds() / tfs) * tfs - tfs;
        } else {
            slot = &*it;
        }
        slot->retiring = false;
        slot->ins = pr->ins;
        slot->spec = pr->best.spec;
        slot->train = pr->best.result.train;
        slot->test = pr->best.result.test;
        slot->riskPct = pr->riskPct;
    }
    std::string summary = "scan done: ";
    if (r.picks.empty()) summary += "no pair passed validation, nothing to trade until the next scan";
    for (size_t i = 0; i < r.picks.size(); ++i) {
        const auto* pr = r.find(r.picks[i]);
        summary += (i ? ", " : "") + r.picks[i] + " (" + pr->best.spec.name + ", risk " + fmt(pr->riskPct, 2) + "%)";
    }
    st_.scan = std::move(r);
    st_.phase = "trading";
    // log() takes the lock itself, so record directly.
    st_.log.push_back(fmtTime(nowSeconds(), true, true) + "  " + summary);
    if (sink_) sink_(st_.log.back());
    logTrade("[auto] " + summary);
}

MarketSnapshot AutoTrader::snapshotFor(const AutoSlot& slot, const std::vector<Candle>& closed) {
    MarketSnapshot m;
    m.category = Category::Linear;
    m.symbol = slot.symbol;
    m.tf = kTimeframes[static_cast<size_t>(cfg_.autoTrade.tfIndex)];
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

void AutoTrader::handleBar(AutoSlot& slot, const std::vector<Candle>& closed) {
    bt::Evaluator ev(closed);
    const size_t i = closed.size() - 1;
    std::optional<Position> pos;
    for (auto& p : broker_->positionsFor(slot.symbol)) pos = p;

    if (cfg_.autoTrade.mode == AutoMode::AiDecides) {
        if (!slot.retiring || pos) aiDecide(slot, closed);
        return;
    }
    if (pos) {
        bool isLong = pos->size > 0;
        const bt::Group& ex = isLong ? slot.spec.exitLong : slot.spec.exitShort;
        double tf = kTimeframes[static_cast<size_t>(cfg_.autoTrade.tfIndex)].seconds;
        bool exitSignal = !ex.empty() && ev.check(ex, i);
        bool timeUp = slot.spec.maxBars > 0 && slot.entryBarTime > 0 && (closed[i].t - slot.entryBarTime) / tf + 1 >= slot.spec.maxBars;
        if (exitSignal || timeUp || (slot.retiring && exitSignal)) {
            if (broker_->env() == TradeEnv::Paper && tickers_.count(slot.symbol))
                broker_->onPrice(slot.symbol, tickers_[slot.symbol].last);
            ActionResult r = broker_->closePosition(slot.symbol, slot.ins);
            broker_->refresh();
            log(slot.symbol + ": exit " + (isLong ? "long" : "short") + (exitSignal ? " on the exit rule" : " after max bars") +
                (r.ok ? " - done" : " - FAILED: " + r.message));
        }
        slot.state = std::string("in a ") + (isLong ? "long" : "short");
        return;
    }
    if (slot.retiring) {
        slot.state = "retired (no position)";
        return;
    }
    int signal = 0;
    if (slot.spec.allowLong && ev.check(slot.spec.entryLong, i)) signal = 1;
    else if (slot.spec.allowShort && ev.check(slot.spec.entryShort, i)) signal = -1;
    if (signal == 0) {
        slot.state = "no signal on the last bar";
        return;
    }
    ruleEntry(slot, closed, signal);
}

void AutoTrader::ruleEntry(AutoSlot& slot, const std::vector<Candle>& closed, int signal) {
    bool isLong = signal > 0;
    std::string side = isLong ? "long" : "short";
    {
        std::lock_guard lock(mu_);
        if (st_.haltedToday) {
            slot.state = "signal ignored: daily loss limit reached";
            return;
        }
    }
    bt::Evaluator ev(closed);
    double price = tickers_.count(slot.symbol) ? tickers_[slot.symbol].last : closed.back().c;
    double stop = 0, target = 0;
    if (!bt::tradeLevels(slot.spec, ev, closed.size() - 1, isLong, price, &stop, &target)) {
        log(slot.symbol + ": " + side + " signal skipped, no valid stop at the current price");
        return;
    }
    RiskLimits lim = limitsNow();
    double riskPct = std::min(slot.riskPct, lim.maxRiskPerTradePct);
    double room = cfg_.autoTrade.maxTotalRiskPct - openRiskPct();
    if (room <= 0.01) {
        log(slot.symbol + ": " + side + " signal skipped, the open risk across pairs is at its cap (" +
            fmt(cfg_.autoTrade.maxTotalRiskPct, 2) + "%)");
        return;
    }
    riskPct = std::min(riskPct, room);
    std::string why;
    if (cfg_.autoTrade.mode == AutoMode::RulesAiCheck) {
        double factor = 1.0;
        if (!aiCheck(slot, closed, isLong, price, stop, target, &factor, &why)) {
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
        std::lock_guard lock(mu_);
        ++st_.tradesToday;
    }
    log(slot.symbol + ": " + v.reason + " (risk " + fmt(riskPct, 2) + "% of equity, stop " + fmt(stop, decimalsOf(slot.ins.tickSizeStr)) +
        (target > 0 ? ", target " + fmt(target, decimalsOf(slot.ins.tickSizeStr)) : "") + ")" +
        (why.empty() ? "" : " - AI: " + why) + (r.ok ? " - done" : " - FAILED: " + r.message));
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
    prompt += "Backtest: training " + fmt(slot.train.netPct, 1) + "% over " + std::to_string(slot.train.trades) +
              " trades, test " + fmt(slot.test.netPct, 1) + "% over " + std::to_string(slot.test.trades) + " trades.\n";
    prompt += "\nApprove the trade unless the data or the news gives a concrete reason not to. You may reduce the "
              "size with size_factor (0 to 1).\n";
    ClaudeRequest ai = aiRequest(cfg_);
    ai.systemPrompt =
        "You review trade signals from a backtested rule-based strategy right before they are executed. You see "
        "the chart, the order book, recent trades, news headlines and the proposed trade. Approve by default: the "
        "rules have an edge on paper. Skip or shrink only for a concrete reason, such as threatening news (a "
        "delisting, hack, exchange maintenance, regulatory action), an extreme move that already happened, or a "
        "market clearly unlike the one the rules were tested on. Keep the reasoning to two sentences.";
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
    return res.structured.value("approve", true) && *sizeFactor > 0.05;
}

void AutoTrader::aiDecide(AutoSlot& slot, const std::vector<Candle>& closed) {
    MarketSnapshot m = snapshotFor(slot, closed);
    AccountSnapshot a;
    a.env = broker_->env();
    a.account = broker_->account();
    for (auto& p : broker_->positionsFor(slot.symbol)) a.position = p;
    for (auto& o : broker_->openOrders())
        if (o.symbol == slot.symbol) a.orders.push_back(o);
    RiskLimits lim = limitsNow();
    lim.maxRiskPerTradePct = std::min(lim.maxRiskPerTradePct, std::max(0.05, slot.riskPct));
    std::string notes = "Backtested rules for this pair (\"" + slot.spec.name + "\": training " + fmt(slot.train.netPct, 1) +
                        "%, test " + fmt(slot.test.netPct, 1) + "%). Use them as your main guide:\n" + bt::describe(slot.spec);
    if (slot.retiring) notes += "\nThis pair was dropped by the latest scan: do not open new positions, only manage or close.";
    {
        std::lock_guard lock(mu_);
        if (st_.haltedToday) notes += "\nThe daily loss limit was reached: do not open new positions today.";
    }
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
    if (slot.retiring && (d->action == AiAction::OpenLong || d->action == AiAction::OpenShort)) d->action = AiAction::Hold;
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
    log(slot.symbol + ": AI " + actionName(d->action) + " (confidence " + fmt(d->confidence, 2) + ") -> " +
        verdictName(v.kind) + ": " + v.reason + (acted ? (r.ok ? " - done" : " - FAILED: " + r.message) : "") +
        ". " + d->reasoning.substr(0, 160));
    slot.state = std::string("AI: ") + actionName(d->action);
}

void AutoTrader::testHandleBar(AutoSlot& slot, const std::vector<Candle>& closed) {
    refreshAccount(true);
    lastPrices_ = 0;
    pollPrices();
    handleBar(slot, closed);
}

void AutoTrader::loop() {
    const auto& a = cfg_.autoTrade;
    const Timeframe& tf = kTimeframes[static_cast<size_t>(a.tfIndex)];
    log(std::string("started on ") + envLabel(broker_->env()) + ": " + autoModeName(a.mode) + ", " + tf.label + ", up to " +
        std::to_string(a.pairs) + " pairs, AI: " + aiName(cfg_));
    setPhase("reading the account");
    refreshAccount(true);
    pollPrices();
    while (!stop_) {
        refreshAccount(false);
        pollPrices();
        bool needScan;
        {
            std::lock_guard lock(mu_);
            needScan = !st_.scan || rescan_ || nowSeconds() >= st_.nextScanAt;
        }
        if (needScan) {
            runScanNow();
            if (stop_) break;
            refreshAccount(true);
        }
        // Daily loss limit: no new entries for the rest of the UTC day.
        {
            std::lock_guard lock(mu_);
            if (!st_.haltedToday && st_.dayStartEquity > 0 && st_.account.valid) {
                double loss = (st_.dayStartEquity - st_.account.equity) / st_.dayStartEquity * 100.0;
                if (loss >= cfg_.autopilot.limits.maxDailyLossPct) {
                    st_.haltedToday = true;
                    st_.log.push_back(fmtTime(nowSeconds(), true, true) + "  daily loss limit reached (" + fmt(loss, 2) +
                                      "%): no new trades until 00:00 UTC; open positions keep their stops");
                    if (sink_) sink_(st_.log.back());
                }
            }
        }
        // Handle closed bars.
        double now = nowSeconds();
        double barStart = std::floor(now / tf.seconds) * tf.seconds;
        double lastClosed = barStart - tf.seconds;
        std::vector<std::string> due;
        {
            std::lock_guard lock(mu_);
            for (const auto& s : st_.slots)
                if (s.lastBar < lastClosed && now - barStart > 3) due.push_back(s.symbol);
        }
        std::string barSummary;
        for (const auto& sym : due) {
            if (stop_) break;
            std::string err;
            auto candles = rest_.klines(Category::Linear, sym, tf.api, 0, 400, &err);
            if (!candles.empty() && candles.back().t + tf.seconds > nowSeconds()) candles.pop_back();  // forming bar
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
            barSummary += (barSummary.empty() ? "" : "; ") + sym + " " + slot.state;
            std::lock_guard lock(mu_);
            for (auto& s : st_.slots)
                if (s.symbol == sym) {
                    s.lastBar = slot.lastBar;
                    s.entryBarTime = slot.entryBarTime;
                    s.trades = slot.trades;
                    s.state = slot.state;
                    s.aiMemory = slot.aiMemory;
                }
        }
        if (!barSummary.empty())
            log(std::string(tf.label) + " bar " + fmtTime(lastClosed, true).substr(11) + " closed: " + barSummary);
        // Drop retired pairs once they are flat.
        {
            std::vector<std::string> flat;
            {
                std::lock_guard lock(mu_);
                for (const auto& s : st_.slots)
                    if (s.retiring) flat.push_back(s.symbol);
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
                double wait = barStart + tf.seconds - nowSeconds();
                st_.phase = "trading - next " + std::string(tf.label) + " bar closes in " + fmt(std::max(0.0, wait) / 60.0, 0) + " min";
            }
        }
        if (!sleepFor(1.0)) break;
    }
    log("stopped (open positions keep their stop-loss and take-profit orders)");
}

}  // namespace cw
