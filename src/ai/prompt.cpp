#include "ai/prompt.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "core/util.hpp"
#include "trading/paper_broker.hpp"

namespace cw {

namespace {

double lastValid(const ind::Series& s) {
    for (size_t i = s.size(); i-- > 0;)
        if (isNum(s[i])) return s[i];
    return kNaN;
}

// Value of the last *closed* bar (second to last element).
double closedValue(const ind::Series& s) {
    if (s.size() < 2) return lastValid(s);
    return s[s.size() - 2];
}

std::string px(double v, int d) { return isNum(v) ? fmt(v, d) : "n/a"; }

std::string size(double v) { return v >= 1000 ? fmtCompact(v) : fmt(v, v >= 10 ? 2 : 4); }

// Order book and trade-flow section (empty when no live data).
std::string bookContext(const MarketSnapshot& m, int pd) {
    std::ostringstream o;
    if (!m.bids.empty() && !m.asks.empty()) {
        const auto& bb = m.bids.front();
        const auto& ba = m.asks.front();
        double mid = (bb.price + ba.price) / 2;
        double bidSum = 0, askSum = 0;
        for (const auto& l : m.bids) bidSum += l.size;
        for (const auto& l : m.asks) askSum += l.size;
        o << "\n## Order book (live snapshot, " << m.bids.size() << " levels per side)\n";
        o << "Best bid " << fmt(bb.price, pd) << " x " << size(bb.size) << ", best ask " << fmt(ba.price, pd) << " x "
          << size(ba.size) << ", spread " << fmt(ba.price - bb.price, pd) << " ("
          << fmt((ba.price - bb.price) / mid * 100, 4) << "%)\n";
        double total = bidSum + askSum;
        o << "Resting size: bids " << size(bidSum) << ", asks " << size(askSum) << " (bids "
          << fmt(total > 0 ? bidSum / total * 100 : 50, 0) << "% of the visible book)\n";
        auto walls = [&](std::vector<BookLevel> v) {
            std::sort(v.begin(), v.end(), [](const BookLevel& a, const BookLevel& b) { return a.size > b.size; });
            std::string out;
            for (size_t i = 0; i < v.size() && i < 3; ++i)
                out += (i ? ", " : "") + fmt(v[i].price, pd) + " x " + size(v[i].size);
            return out;
        };
        o << "Largest bids: " << walls(m.bids) << "; largest asks: " << walls(m.asks) << "\n";
        o << "Asks (nearest first): ";
        for (size_t i = 0; i < m.asks.size() && i < 12; ++i) o << (i ? "; " : "") << fmt(m.asks[i].price, pd) << " x " << size(m.asks[i].size);
        o << "\nBids (nearest first): ";
        for (size_t i = 0; i < m.bids.size() && i < 12; ++i) o << (i ? "; " : "") << fmt(m.bids[i].price, pd) << " x " << size(m.bids[i].size);
        o << "\n";
    }
    if (!m.trades.empty()) {
        double buy = 0, sell = 0, notional = 0, vol = 0;
        const PublicTrade* biggest = &m.trades.front();
        for (const auto& t : m.trades) {
            (t.buy ? buy : sell) += t.size;
            notional += t.price * t.size;
            vol += t.size;
            if (t.size > biggest->size) biggest = &t;
        }
        double span = m.trades.front().time - m.trades.back().time;
        o << "\n## Recent trades (last " << m.trades.size() << ", over " << fmt(span, 0) << " s)\n";
        o << "Aggressive buys " << size(buy) << ", sells " << size(sell) << " (buys "
          << fmt(vol > 0 ? buy / vol * 100 : 50, 0) << "%), volume-weighted price " << fmt(vol > 0 ? notional / vol : 0, pd)
          << ", largest " << (biggest->buy ? "buy " : "sell ") << size(biggest->size) << " @ " << fmt(biggest->price, pd)
          << "\n";
    }
    return o.str();
}

}  // namespace

std::string buildMarketContext(const MarketSnapshot& m, int candleCount) {
    std::ostringstream o;
    const int pd = std::max(decimalsOf(m.ins.tickSizeStr), 0);
    const auto& c = m.candles;
    double last = m.ticker.last > 0 ? m.ticker.last : (c.empty() ? 0 : c.back().c);

    o << "## Market\n";
    o << "Exchange: Bybit, category: " << categoryLabel(m.category) << " (" << categoryApi(m.category) << ")\n";
    o << "Symbol: " << m.symbol << "   Timeframe: " << m.tf.label << "\n";
    o << "Current time (UTC): " << fmtTime(nowSeconds(), false, true) << "\n";
    o << "Last price: " << px(last, pd);
    if (m.ticker.mark > 0) o << "   Mark: " << px(m.ticker.mark, pd);
    if (m.ticker.bid > 0) o << "   Bid/Ask: " << px(m.ticker.bid, pd) << " / " << px(m.ticker.ask, pd);
    o << "\n";
    if (m.ticker.high24h > 0) {
        o << "24h: change " << fmt(m.ticker.change24hPct, 2) << "%, high " << px(m.ticker.high24h, pd) << ", low "
          << px(m.ticker.low24h, pd) << ", turnover " << fmtCompact(m.ticker.turnover24h) << " USDT\n";
    }
    if (m.category != Category::Spot && m.ticker.fundingRate != 0) {
        o << "Funding rate: " << fmt(m.ticker.fundingRate * 100, 4) << "% per 8h";
        if (m.ticker.openInterest > 0) o << "   Open interest: " << fmtCompact(m.ticker.openInterest);
        o << "\n";
    }
    o << "Instrument: tick size " << m.ins.tickSizeStr << ", qty step " << m.ins.qtyStepStr << ", min qty "
      << fmt(m.ins.minOrderQty, 8) << ", max leverage " << fmt(m.ins.maxLeverage, 0) << "x\n";

    if (c.size() >= 3) {
        auto cl = ind::closes(c);
        auto e20 = ind::ema(cl, 20), e50 = ind::ema(cl, 50), e200 = ind::ema(cl, 200);
        auto r = ind::rsi(cl, 14);
        auto mc = ind::macd(cl, 12, 26, 9);
        auto a = ind::atr(c, 14);
        auto bb = ind::bollinger(cl, 20, 2);
        auto ad = ind::adx(c, 14);
        auto st = ind::stochastic(c, 14, 3, 3);
        auto sup = ind::supertrend(c, 10, 3);
        auto vol = ind::volumes(c);
        auto volMa = ind::sma(vol, 20);

        o << "\n## Indicators (values at the last CLOSED bar)\n";
        o << "EMA20 " << px(closedValue(e20), pd) << ", EMA50 " << px(closedValue(e50), pd) << ", EMA200 "
          << px(closedValue(e200), pd) << "\n";
        o << "RSI14 " << px(closedValue(r), 1) << "\n";
        o << "MACD(12,26,9) line " << px(closedValue(mc.macd), pd + 1) << ", signal "
          << px(closedValue(mc.signal), pd + 1) << ", histogram " << px(closedValue(mc.hist), pd + 1) << "\n";
        double atrV = closedValue(a);
        o << "ATR14 " << px(atrV, pd);
        if (isNum(atrV) && last > 0) o << " (" << fmt(atrV / last * 100, 2) << "% of price)";
        o << "\n";
        o << "Bollinger(20,2) upper " << px(closedValue(bb.upper), pd) << ", mid " << px(closedValue(bb.mid), pd)
          << ", lower " << px(closedValue(bb.lower), pd) << "\n";
        o << "ADX14 " << px(closedValue(ad.adx), 1) << " (+DI " << px(closedValue(ad.plusDi), 1) << ", -DI "
          << px(closedValue(ad.minusDi), 1) << ")\n";
        o << "Stochastic(14,3,3) %K " << px(closedValue(st.k), 1) << ", %D " << px(closedValue(st.d), 1) << "\n";
        int dir = sup.dir.size() >= 2 ? sup.dir[sup.dir.size() - 2] : 0;
        double stLevel = dir > 0 ? closedValue(sup.up) : closedValue(sup.down);
        o << "Supertrend(10,3) " << (dir > 0 ? "UP" : dir < 0 ? "DOWN" : "n/a") << " at " << px(stLevel, pd) << "\n";
        double v = c.size() >= 2 ? c[c.size() - 2].v : kNaN;
        double vm = closedValue(volMa);
        if (isNum(v) && isNum(vm) && vm > 0) o << "Volume vs 20-bar average: " << fmt(v / vm, 2) << "x\n";

        // Indicators the user has on the chart.
        bool header = false;
        for (const auto& inst : m.chartIndicators) {
            const auto* def = ind::find(inst.id);
            if (!def || !inst.visible) continue;
            auto out = def->compute(c, inst.params, inst.color);
            std::string line;
            for (const auto& l : out.lines) {
                double val = closedValue(l.v);
                if (!isNum(val)) continue;
                if (!line.empty()) line += ", ";
                line += l.name + " " + fmt(val, std::abs(val) >= 1000 ? 2 : pd + 1);
            }
            if (line.empty()) continue;
            if (!header) {
                o << "On the user's chart: ";
                header = true;
            } else {
                o << "; ";
            }
            o << ind::label(inst) << " [" << line << "]";
        }
        if (header) o << "\n";

        // Range statistics.
        size_t n = c.size();
        auto rangeOf = [&](size_t bars) {
            double hi = -INFINITY, lo = INFINITY;
            for (size_t i = n - std::min(n, bars); i < n; ++i) {
                hi = std::max(hi, c[i].h);
                lo = std::min(lo, c[i].l);
            }
            return std::pair{hi, lo};
        };
        auto [h50, l50] = rangeOf(50);
        auto [hAll, lAll] = rangeOf(n);
        o << "Range last 50 bars: high " << px(h50, pd) << ", low " << px(l50, pd) << ". Range of all " << n
          << " loaded bars: high " << px(hAll, pd) << ", low " << px(lAll, pd) << "\n";
    }

    o << bookContext(m, pd);
    if (!m.news.empty() || !m.marketNews.empty()) {
        o << "\n## News (headlines; judge relevance yourself, they may be old or unrelated to price)\n";
        if (!m.news.empty()) o << "About this coin:\n" << news::toPrompt(m.news, nowSeconds());
        if (!m.marketNews.empty()) o << "General crypto market:\n" << news::toPrompt(m.marketNews, nowSeconds());
    }

    int count = std::min<int>(candleCount, static_cast<int>(c.size()));
    if (count > 0) {
        o << "\n## Candles (" << m.tf.label << ", oldest first, times UTC; the LAST row is the current bar and is "
          << "still forming)\n";
        o << "time,open,high,low,close,volume\n";
        for (size_t i = c.size() - count; i < c.size(); ++i) {
            const auto& k = c[i];
            o << fmtTime(k.t, false) << "," << fmt(k.o, pd) << "," << fmt(k.h, pd) << "," << fmt(k.l, pd) << ","
              << fmt(k.c, pd) << "," << fmtCompact(k.v) << "\n";
        }
    }
    return o.str();
}

static std::string accountSection(const AccountSnapshot& a, int pd) {
    std::ostringstream o;
    o << "## Account (" << envLabel(a.env) << ")\n";
    if (a.account.valid) {
        o << "Equity " << fmt(a.account.equity, 2) << " USDT, available " << fmt(a.account.available, 2)
          << " USDT, unrealized PnL " << fmt(a.account.upnl, 2) << " USDT\n";
    } else {
        o << "Account state unavailable" << (a.account.error.empty() ? "" : " (" + a.account.error + ")") << "\n";
    }
    if (a.position) {
        const auto& p = *a.position;
        o << "Open position: " << (p.size > 0 ? "LONG " : "SHORT ") << fmt(std::fabs(p.size), 6) << " @ entry "
          << fmt(p.entry, pd) << ", mark " << fmt(p.mark, pd) << ", leverage " << fmt(p.leverage, 0)
          << "x, unrealized PnL " << fmt(p.upnl, 2) << " USDT, stop-loss "
          << (p.stopLoss > 0 ? fmt(p.stopLoss, pd) : "none") << ", take-profit "
          << (p.takeProfit > 0 ? fmt(p.takeProfit, pd) : "none") << "\n";
    } else {
        o << "Open position: none\n";
    }
    if (!a.orders.empty()) {
        o << "Open orders:\n";
        for (const auto& ord : a.orders)
            o << "- " << sideApi(ord.side) << " " << fmt(ord.qty, 6) << " @ " << fmt(ord.price, pd)
              << (ord.reduceOnly ? " (reduce-only)" : "") << "\n";
    }
    return o.str();
}

std::string analysisSystemPrompt() {
    return "You are an experienced crypto market analyst working inside a charting app. You receive live Bybit "
           "market data: candles, indicator readings and sometimes the user's open position. Give a clear, "
           "specific technical analysis grounded only in the data provided. Use concrete price levels. "
           "Structure:\n"
           "# Summary (2-3 sentences, overall bias and confidence)\n"
           "# Trend & structure\n# Key levels (support / resistance with prices)\n# Momentum & volatility\n"
           "# Scenarios (bullish and bearish, each with trigger, target and invalidation)\n"
           "# Risk notes (including the user's position if there is one)\n"
           "Use short bullet points. Plain text with '#' headings and '-' bullets only - no tables, no bold. "
           "Do not invent data you were not given (news, on-chain, order flow). End with one line saying this "
           "is analysis, not financial advice.";
}

std::string buildAnalysisPrompt(const MarketSnapshot& m, const AccountSnapshot* acct, int candleCount,
                                const std::string& question) {
    std::ostringstream o;
    o << buildMarketContext(m, candleCount) << "\n";
    if (acct) o << accountSection(*acct, decimalsOf(m.ins.tickSizeStr)) << "\n";
    if (!question.empty()) o << "## The user's question\n" << question << "\n\nAnswer the question first, then give "
                                "the supporting analysis.\n";
    else o << "Analyze this chart now.\n";
    return o.str();
}

std::string strategySystemPrompt() {
    return "You are a trading coach and strategy designer inside a charting app. The user is still learning, so "
           "explain simply and concretely, without jargon you do not explain.\n\n"
           "From the data provided (candles, indicators, live order book, recent trades, funding, the user's "
           "position) design ONE concrete, rule-based strategy that suits how THIS market has behaved on THIS "
           "timeframe. Rules must be mechanical enough to check bar by bar: exact indicator settings, exact entry "
           "conditions on closed bars, where the stop goes, where the target goes, and position size as a % of "
           "account risk. Write rules as short imperative sentences.\n\n"
           "Then show the rules on the past: pick 3 to 6 examples from the candle table where the entry rule "
           "triggered. For each, use the exact `time` value of the entry bar from the table, an entry price inside "
           "that bar's high-low range, and the stop and target your rules produce. Report what actually happened "
           "next in the table: the exact `time` of the bar where the stop or target was hit and that price, or "
           "exit_time \"\" and outcome \"open\" if neither was hit. Include at least one losing example if one "
           "exists; an honest record matters more than a good-looking one. The app re-checks every example "
           "against the real candles and shows the user any mismatch.\n\n"
           "Also give: the key price levels the rules use; the current setup (does the strategy say to enter now, "
           "or what has to happen first, with entry/stop/target, or bias none and zeros); indicators to add to the "
           "chart (only ids from the allowed list, with parameters in the listed order) so the user can see the "
           "rules; and the main risks, including when this strategy stops working. The order book and trade flow "
           "are a snapshot of right now: use them for the current setup, not for the past examples. Mention once "
           "in the risks that this is educational, not financial advice.";
}

std::string buildStrategyPrompt(const MarketSnapshot& m, const AccountSnapshot* acct, int candleCount,
                                const std::string& userRequest) {
    std::ostringstream o;
    o << buildMarketContext(m, candleCount) << "\n";
    if (acct) o << accountSection(*acct, decimalsOf(m.ins.tickSizeStr)) << "\n";
    o << "## Indicators the chart can draw (id: name, parameters in order)\n";
    for (const auto& def : ind::registry()) {
        o << "- " << def.id << ": " << def.name;
        if (!def.params.empty()) {
            o << " (";
            for (size_t i = 0; i < def.params.size(); ++i)
                o << (i ? ", " : "") << def.params[i].name << " default " << fmt(def.params[i].def, def.params[i].integer ? 0 : 2);
            o << ")";
        }
        o << "\n";
    }
    if (!userRequest.empty()) o << "\n## What the user asked for\n" << userRequest << "\n";
    o << "\nDesign the strategy now.\n";
    return o.str();
}

std::string autopilotSystemPrompt() {
    return "You are the decision engine of an automated trading assistant for Bybit USDT perpetual futures. "
           "Each call you receive fresh market data for ONE symbol and the account state, and you return exactly "
           "one decision as JSON matching the provided schema.\n\n"
           "Actions:\n"
           "- hold: do nothing (the default when there is no clear edge).\n"
           "- open_long / open_short: open a position at market. Give size_usdt (position notional), leverage, "
           "stop_loss and take_profit prices. Only when no position is open.\n"
           "- close: close the open position at market.\n"
           "- update_stops: move stop_loss / take_profit of the open position (e.g. trail a stop).\n\n"
           "Rules:\n"
           "- Software enforces hard risk limits after you answer; decisions that break them are rejected. "
           "Respect them so your decision can execute.\n"
           "- Every new position needs a stop-loss at a level that invalidates the trade idea (use structure and "
           "ATR), and a take-profit giving at least the required reward/risk.\n"
           "- Fees are about 0.055% per side; avoid trades whose expected move is small relative to fees.\n"
           "- Prefer hold over low-quality setups. Do not flip-flop: respect the reasoning of your recent "
           "decisions unless the data changed.\n"
           "- The last candle is still forming; base signals on closed bars.\n"
           "- confidence is your honest probability that the action is right (0..1).\n"
           "- For fields that do not apply to the action, use 0 (leverage 1).\n"
           "- reasoning: 2-5 sentences citing the specific data that drove the decision.";
}

std::string buildAutopilotPrompt(const MarketSnapshot& m, const AccountSnapshot& acct, const RiskLimits& lim,
                                 const std::vector<std::string>& recent, int candleCount,
                                 const std::string& userStrategy) {
    std::ostringstream o;
    int pd = decimalsOf(m.ins.tickSizeStr);
    o << buildMarketContext(m, candleCount) << "\n";
    o << accountSection(acct, pd) << "\n";
    o << "## Hard risk limits (enforced by software)\n";
    o << "- Max position notional: " << fmt(lim.maxPositionUsdt, 2) << " USDT\n";
    o << "- Max leverage: " << lim.maxLeverage << "x\n";
    o << "- Max loss at stop-loss per trade: " << fmt(lim.maxRiskPerTradePct, 2) << "% of equity (size is reduced "
      << "to fit)\n";
    o << "- Stop-loss required on new positions: " << (lim.requireStopLoss ? "yes" : "no") << "\n";
    if (lim.minRewardRisk > 0) o << "- Minimum reward/risk: " << fmt(lim.minRewardRisk, 2) << "\n";
    o << "- Minimum confidence to act: " << fmt(lim.minConfidence, 2) << "\n";
    o << "- Shorts allowed: " << (lim.allowShorts ? "yes" : "no") << "\n";
    o << "- Max new trades per day: " << lim.maxTradesPerDay << ", daily loss limit " << fmt(lim.maxDailyLossPct, 2)
      << "%\n";
    o << "- Taker fee per side: " << fmt(PaperBroker::kTakerFee * 100, 3) << "%\n\n";
    if (!recent.empty()) {
        o << "## Your recent decisions (oldest first)\n";
        for (const auto& r : recent) o << "- " << r << "\n";
        o << "\n";
    }
    if (!userStrategy.empty()) {
        o << "## Strategy notes from the user (follow them unless they conflict with the risk limits)\n"
          << userStrategy << "\n\n";
    }
    o << "Return your decision now.\n";
    return o.str();
}

}  // namespace cw
