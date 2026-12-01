#include "backtest/engine.hpp"

#include <algorithm>
#include <cmath>

#include "core/util.hpp"

namespace cw::bt {

// ---- Evaluator -----------------------------------------------------------------

const ind::OutLine* Evaluator::line(const std::string& id, const std::vector<double>& params, int lineIdx) {
    std::string key = id;
    for (double p : params) key += "," + std::to_string(p);
    auto it = cache_.find(key);
    if (it == cache_.end()) {
        const ind::IndicatorDef* def = ind::find(id);
        if (!def) return nullptr;
        it = cache_.emplace(key, def->compute(c_, params, 0)).first;
    }
    const auto& lines = it->second.lines;
    if (lineIdx < 0 || lineIdx >= static_cast<int>(lines.size())) return nullptr;
    return &lines[static_cast<size_t>(lineIdx)];
}

double Evaluator::value(const Operand& o, size_t bar) {
    if (o.kind == Operand::Kind::Value) return o.value;
    if (bar < static_cast<size_t>(o.shift)) return kNaN;
    size_t j = bar - static_cast<size_t>(o.shift);
    if (j >= c_.size()) return kNaN;
    if (o.kind == Operand::Kind::Price) {
        const Candle& k = c_[j];
        if (o.field == "open") return k.o;
        if (o.field == "high") return k.h;
        if (o.field == "low") return k.l;
        if (o.field == "hl2") return (k.h + k.l) / 2;
        if (o.field == "hlc3") return (k.h + k.l + k.c) / 3;
        if (o.field == "volume") return k.v;
        return k.c;
    }
    const ind::OutLine* l = line(o.id, o.params, o.line);
    if (!l) return kNaN;
    // A line drawn with a shift shows at bar j the value computed at j - shift.
    long k = static_cast<long>(j) - l->shift;
    if (k < 0 || k > static_cast<long>(bar) || static_cast<size_t>(k) >= l->v.size()) return kNaN;  // never peek ahead
    return l->v[static_cast<size_t>(k)];
}

bool Evaluator::check(const Group& g, size_t bar) {
    if (g.empty()) return false;
    for (const auto& c : g.conditions) {
        double a = value(c.left, bar), b = value(c.right, bar);
        bool ok = false;
        if (isNum(a) && isNum(b)) {
            switch (c.op) {
                case Op::Gt: ok = a > b; break;
                case Op::Lt: ok = a < b; break;
                case Op::Ge: ok = a >= b; break;
                case Op::Le: ok = a <= b; break;
                case Op::CrossAbove:
                case Op::CrossBelow: {
                    if (bar == 0) break;
                    double pa = value(c.left, bar - 1), pb = value(c.right, bar - 1);
                    if (!isNum(pa) || !isNum(pb)) break;
                    ok = c.op == Op::CrossAbove ? (a > b && pa <= pb) : (a < b && pa >= pb);
                    break;
                }
            }
        }
        if (g.any && ok) return true;
        if (!g.any && !ok) return false;
    }
    return !g.any;
}

double Evaluator::atr(int period, size_t bar) {
    const ind::OutLine* l = line("atr", {static_cast<double>(period)}, 0);
    if (!l || bar >= l->v.size()) return kNaN;
    return l->v[bar];
}

// ---- Levels --------------------------------------------------------------------

bool tradeLevels(const Spec& s, Evaluator& ev, size_t i, bool isLong, double entry, double* stop, double* target) {
    const auto& c = ev.candles();
    double dir = isLong ? 1.0 : -1.0;
    double st = kNaN;
    switch (s.stop.type) {
        case StopRule::Type::Atr: {
            double a = ev.atr(s.stop.period, i);
            if (isNum(a) && a > 0) st = entry - dir * s.stop.value * a;
            break;
        }
        case StopRule::Type::Percent: st = entry * (1 - dir * s.stop.value / 100.0); break;
        case StopRule::Type::Swing: {
            size_t from = i + 1 >= static_cast<size_t>(s.stop.period) ? i + 1 - static_cast<size_t>(s.stop.period) : 0;
            double ext = isLong ? INFINITY : -INFINITY;
            for (size_t k = from; k <= i; ++k) ext = isLong ? std::min(ext, c[k].l) : std::max(ext, c[k].h);
            st = ext * (1 - dir * s.stop.value / 100.0);
            break;
        }
    }
    if (!isNum(st) || (isLong ? st >= entry : st <= entry)) return false;
    double risk = std::fabs(entry - st);
    if (risk < entry * 0.0003) return false;  // a stop this close is just noise
    double tg = 0;
    switch (s.target.type) {
        case TargetRule::Type::None: break;
        case TargetRule::Type::R: tg = entry + dir * s.target.value * risk; break;
        case TargetRule::Type::Atr: {
            double a = ev.atr(s.target.period, i);
            if (isNum(a)) tg = entry + dir * s.target.value * a;
            break;
        }
        case TargetRule::Type::Percent: tg = entry * (1 + dir * s.target.value / 100.0); break;
    }
    if (tg != 0 && (isLong ? tg <= entry : tg >= entry)) tg = 0;
    if (tg < 0) tg = 0;
    *stop = st;
    *target = tg;
    return true;
}

// ---- Simulation ----------------------------------------------------------------

static Stats segmentStats(const Result& r, size_t from, size_t to, const Config& cfg, bool isTrain) {
    Stats s;
    if (to <= from || r.equity.empty()) return s;
    to = std::min(to, r.equity.size());
    double grossWin = 0, grossLoss = 0, sumR = 0;
    for (const auto& t : r.trades) {
        if (t.entryBar < from || t.entryBar >= to) continue;
        ++s.trades;
        if (t.pnl > 0) {
            ++s.wins;
            grossWin += t.pnl;
        } else {
            grossLoss -= t.pnl;
        }
        sumR += t.r;
    }
    double startEq = from > 0 ? r.equity[from - 1] : cfg.startEquity;
    double endEq = r.equity[to - 1];
    s.netPct = startEq > 0 ? (endEq - startEq) / startEq * 100.0 : 0;
    double peak = startEq, dd = 0;
    for (size_t i = from; i < to; ++i) {
        peak = std::max(peak, r.equity[i]);
        if (peak > 0) dd = std::max(dd, (peak - r.equity[i]) / peak * 100.0);
    }
    s.maxDrawdownPct = dd;
    s.winRate = s.trades ? 100.0 * s.wins / s.trades : 0;
    s.profitFactor = grossLoss > 0 ? grossWin / grossLoss : (grossWin > 0 ? 99.0 : 0);
    s.avgR = s.trades ? sumR / s.trades : 0;
    double needed = isTrain ? 15.0 : 6.0;
    s.score = s.netPct / std::max(dd, 3.0) * std::min(1.0, s.trades / needed);
    return s;
}

Result run(const Spec& s, Evaluator& ev, const Config& cfg) {
    const auto& c = ev.candles();
    Result r;
    const size_t n = c.size();
    r.equity.assign(n, cfg.startEquity);
    r.splitBar = static_cast<size_t>(std::floor(n * cfg.trainFrac));
    if (n < 30) return r;

    const double slip = cfg.slippagePct / 100.0;
    double cash = cfg.startEquity;  // realized equity
    bool inPos = false;
    Trade cur;
    int pendingEntry = 0;  // +1 long, -1 short, filled at the next open
    size_t signalBar = 0;
    bool pendingExit = false;
    std::string pendingExitReason;

    auto closeTrade = [&](size_t bar, double price, const char* reason) {
        double fee = cur.qty * price * cfg.feeRate;
        double gross = (cur.isLong ? price - cur.entry : cur.entry - price) * cur.qty;
        double entryFee = cur.qty * cur.entry * cfg.feeRate;
        cur.exit = price;
        cur.exitBar = bar;
        cur.exitTime = c[bar].t;
        cur.pnl = gross - fee - entryFee;
        double riskAmt = std::fabs(cur.entry - cur.stop) * cur.qty;
        cur.r = riskAmt > 0 ? cur.pnl / riskAmt : 0;
        cur.reason = reason;
        cash += gross - fee;  // entry fee was paid at entry
        r.trades.push_back(cur);
        inPos = false;
    };

    for (size_t i = 1; i < n; ++i) {
        const Candle& k = c[i];
        // 1) Orders placed at the previous close fill at this open.
        if (inPos && pendingExit) {
            double px = k.o * (cur.isLong ? 1 - slip : 1 + slip);
            closeTrade(i, px, pendingExitReason.c_str());
        }
        pendingExit = false;
        if (!inPos && pendingEntry != 0 && cash > 0) {
            bool isLong = pendingEntry > 0;
            double entry = k.o * (isLong ? 1 + slip : 1 - slip);
            double st = 0, tg = 0;
            if (tradeLevels(s, ev, signalBar, isLong, entry, &st, &tg)) {
                double riskAmt = cash * s.riskPct / 100.0;
                double qty = riskAmt / std::fabs(entry - st);
                qty = std::min(qty, cash * cfg.maxLeverage / entry);
                if (qty > 0) {
                    cur = Trade{};
                    cur.isLong = isLong;
                    cur.entryBar = i;
                    cur.entryTime = k.t;
                    cur.entry = entry;
                    cur.stop = st;
                    cur.target = tg;
                    cur.qty = qty;
                    cash -= qty * entry * cfg.feeRate;
                    inPos = true;
                }
            }
        }
        pendingEntry = 0;

        // 2) Stop / target inside this bar (stop first when both are touched).
        if (inPos) {
            bool L = cur.isLong;
            bool gapStop = L ? k.o <= cur.stop : k.o >= cur.stop;
            bool hitStop = L ? k.l <= cur.stop : k.h >= cur.stop;
            bool hitTarget = cur.target > 0 && (L ? k.h >= cur.target : k.l <= cur.target);
            bool gapTarget = cur.target > 0 && (L ? k.o >= cur.target : k.o <= cur.target);
            if (gapStop) closeTrade(i, k.o * (L ? 1 - slip : 1 + slip), "stop");
            else if (hitStop) closeTrade(i, cur.stop * (L ? 1 - slip : 1 + slip), "stop");
            else if (gapTarget && i > cur.entryBar) closeTrade(i, k.o, "target");
            else if (hitTarget) closeTrade(i, cur.target, "target");
        }

        // 3) Signals on this bar's close, executed at the next open.
        if (inPos) {
            const Group& ex = cur.isLong ? s.exitLong : s.exitShort;
            if (!ex.empty() && ev.check(ex, i)) {
                pendingExit = true;
                pendingExitReason = "signal";
            } else if (s.maxBars > 0 && static_cast<int>(i - cur.entryBar + 1) >= s.maxBars) {
                pendingExit = true;
                pendingExitReason = "time";
            }
        } else if (i + 1 < n) {
            if (s.allowLong && ev.check(s.entryLong, i)) pendingEntry = 1;
            else if (s.allowShort && ev.check(s.entryShort, i)) pendingEntry = -1;
            signalBar = i;
        }

        // 4) Mark to market.
        double eq = cash;
        if (inPos) eq += (cur.isLong ? k.c - cur.entry : cur.entry - k.c) * cur.qty;
        r.equity[i] = eq;
        if (eq <= 0) {  // account wiped out
            if (inPos) closeTrade(i, k.c, "end");
            for (size_t j = i; j < n; ++j) r.equity[j] = std::max(0.0, eq);
            break;
        }
    }
    if (inPos) {
        closeTrade(n - 1, c[n - 1].c, "end");
        r.equity[n - 1] = cash;
    }

    r.all = segmentStats(r, 1, n, cfg, true);
    r.train = segmentStats(r, 1, r.splitBar, cfg, true);
    r.test = segmentStats(r, r.splitBar, n, cfg, false);
    // "Made money" means more than half a percent, so flat results do not count.
    r.validated = r.train.netPct > 0.5 && r.test.netPct > 0.5 && r.train.trades >= 8 && r.test.trades >= 3;
    // Rank by the weaker of the two periods, so a strategy has to work in both;
    // validated strategies first, ones with almost no trades last.
    r.rankKey = std::min(r.train.score, r.test.score);
    if (r.validated) r.rankKey += 1000.0;
    else if (r.all.trades < 10) r.rankKey -= 1000.0;
    return r;
}

double buyAndHoldPct(const std::vector<Candle>& c, size_t from, size_t to) {
    if (c.empty() || from >= c.size()) return 0;
    to = std::min(to, c.size() - 1);
    double a = c[from].o;
    return a > 0 ? (c[to].c - a) / a * 100.0 : 0;
}

}  // namespace cw::bt
