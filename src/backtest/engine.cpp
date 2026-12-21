#include "backtest/engine.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "core/util.hpp"
#include "indicators/compass.hpp"
#include "indicators/odds.hpp"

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

const ind::OutLine* Evaluator::lineFor(const Operand& o) {
    auto it = shortcut_.find(&o);
    if (it != shortcut_.end()) return it->second;
    const ind::OutLine* l = line(o.id, o.params, o.line);
    shortcut_[&o] = l;
    return l;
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
        // Calendar fields of the bar's open time (UTC). 1970-01-01 was a Thursday.
        if (o.field == "hour") return std::floor(std::fmod(k.t, 86400.0) / 3600.0);
        if (o.field == "weekday") return static_cast<double>((static_cast<long long>(std::floor(k.t / 86400.0)) + 3) % 7);
        return k.c;
    }
    const ind::OutLine* l = lineFor(o);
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

double Evaluator::realAtr(size_t realBar) {
    if (!map_) return atr(14, realBar);
    if (realAtr_.empty()) realAtr_ = ind::atr(*real_, 14);
    return realBar < realAtr_.size() ? realAtr_[realBar] : kNaN;
}

double Evaluator::dayMove(size_t bar) {
    if (dayMove_.size() != c_.size()) dayMove_ = odds::dayMoves(c_);
    return bar < dayMove_.size() ? dayMove_[bar] : kNaN;
}

double Evaluator::oddsTarget() {
    if (oddsTarget_ < 0) oddsTarget_ = odds::targetFor(compass::guessBarSeconds(c_));
    return oddsTarget_;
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
        case StopRule::Type::Move: {
            double m = ev.dayMove(i);
            if (isNum(m) && m > 0) st = entry * std::exp(-dir * s.stop.value * m);
            break;
        }
        case StopRule::Type::Line: {
            double v = ev.value(s.stop.level, i);
            if (isNum(v) && v > 0) st = v * (1 - dir * s.stop.value / 100.0);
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
        case TargetRule::Type::Move: {  // 0 day moves: the Odds chart's own target for these bars
            double m = ev.dayMove(i);
            const double moves = s.target.value > 0 ? s.target.value : ev.oddsTarget();
            if (isNum(m) && m > 0) tg = entry * std::exp(dir * moves * m);
            break;
        }
        case TargetRule::Type::Line: {
            double v = ev.value(s.target.level, i);
            if (!isNum(v) || (isLong ? v <= entry : v >= entry)) return false;  // no target, or already past it
            tg = v;
            break;
        }
    }
    if (tg != 0 && (isLong ? tg <= entry : tg >= entry)) tg = 0;
    if (tg < 0) tg = 0;
    *stop = st;
    *target = tg;
    return true;
}

double trailStop(const Spec& s, Evaluator& ev, size_t bar, bool isLong, double entry, double initialStop,
                 double currentStop) {
    const auto& c = ev.candles();
    if (bar >= c.size()) return currentStop;
    double st = currentStop;
    if (s.trail.type == TrailRule::Type::Breakeven) {
        double risk = std::fabs(entry - initialStop);
        double favour = isLong ? c[bar].h - entry : entry - c[bar].l;
        if (risk > 0 && favour >= s.trail.value * risk) st = isLong ? std::max(st, entry) : std::min(st, entry);
    } else if (s.trail.type == TrailRule::Type::Atr) {
        double a = ev.atr(s.trail.period, bar);
        if (isNum(a) && a > 0) {
            double cand = isLong ? c[bar].c - s.trail.value * a : c[bar].c + s.trail.value * a;
            st = isLong ? std::max(st, cand) : std::min(st, cand);
        }
    }
    // Never put the stop on the wrong side of the last close.
    if (isLong ? st >= c[bar].c : st <= c[bar].c) return currentStop;
    return st;
}

// ---- Simulation ----------------------------------------------------------------

static Stats segmentStats(const Result& r, size_t from, size_t to, const Config& cfg) {
    Stats s;
    if (to <= from || r.equity.empty()) return s;
    to = std::min(to, r.equity.size());
    double grossWin = 0, grossLoss = 0;
    std::vector<double> rs;
    for (const auto& t : r.trades) {
        if (t.entryBar < from || t.entryBar >= to) continue;
        ++s.trades;
        if (t.pnl > 0) {
            ++s.wins;
            grossWin += t.pnl;
        } else {
            grossLoss -= t.pnl;
        }
        rs.push_back(t.r);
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
    if (!rs.empty()) {
        double mean = std::accumulate(rs.begin(), rs.end(), 0.0) / rs.size();
        s.avgR = mean;
        if (rs.size() >= 2) {
            double var = 0;
            for (double x : rs) var += (x - mean) * (x - mean);
            var /= (rs.size() - 1);
            double sd = std::sqrt(var);
            s.tStat = sd > 1e-12 ? mean / sd * std::sqrt(static_cast<double>(rs.size())) : (mean > 0 ? 10.0 : 0.0);
        }
    }
    s.score = s.tStat;
    return s;
}

Result run(const Spec& s, Evaluator& ev, const Config& cfg) {
    struct Reset {
        Evaluator& e;
        ~Reset() { e.resetShortcuts(); }
    } reset{ev};
    ev.resetShortcuts();
    const auto& c = ev.real();  // orders fill on real candles
    const size_t nSig = ev.candles().size();  // signals come from these bars
    Result r;
    const size_t n = c.size();
    r.equity.assign(n, cfg.startEquity);
    r.splitBar = static_cast<size_t>(std::floor(n * (1.0 - cfg.holdoutFrac)));
    if (n < 30) return r;

    double cash = cfg.startEquity;
    bool inPos = false;
    Trade cur;
    int pendingEntry = 0;  // +1 long, -1 short, filled at the next open
    size_t signalBar = 0;
    bool pendingExit = false;
    std::string pendingExitReason;
    size_t fi = 0;  // next funding event
    while (fi < cfg.funding.size() && cfg.funding[fi].first <= c[0].t) ++fi;

    // A market order at the open slips by the base amount whatever the timeframe.
    // A stop-loss is a market order fired into a fast move, so it slips more:
    // a share of the recent volatility (ATR) on top.
    const double slip = cfg.slippagePct / 100.0;
    auto stopSlipAt = [&](size_t i) {
        double extra = 0;
        if (cfg.volSlippage > 0 && i > 0) {
            double a = ev.realAtr(i - 1);
            if (isNum(a) && c[i].o > 0) extra = cfg.volSlippage * a / c[i].o * 100.0;
        }
        return slip + extra / 100.0;
    };

    auto closeTrade = [&](size_t bar, double price, const char* reason) {
        double fee = cur.qty * price * cfg.feeRate;
        double gross = (cur.isLong ? price - cur.entry : cur.entry - price) * cur.qty;
        double entryFee = cur.qty * cur.entry * cfg.feeRate;
        cur.exit = price;
        cur.exitBar = bar;
        cur.exitTime = c[bar].t;
        cur.pnl = gross - fee - entryFee - cur.funding;
        double riskAmt = cur.unitRisk > 0 ? cur.unitRisk : std::fabs(cur.entry - cur.initialStop) * cur.qty;
        cur.r = riskAmt > 0 ? cur.pnl / riskAmt : 0;
        cur.reason = reason;
        cash += gross - fee;  // entry fee and funding were paid along the way
        r.trades.push_back(cur);
        inPos = false;
    };

    // Pyramiding: the first unit's size, the newest fill, the step between adds and the stop distance.
    double unitQty = 0, lastFill = 0, stepAmt = 0, stopDist = 0;
    bool pendingAdd = false;

    size_t sp = 0;  // next signal bar not seen yet
    while (sp < nSig && ev.realIndex(sp) < 1) ++sp;
    for (size_t i = 1; i < n; ++i) {
        const Candle& k = c[i];
        // 0) Funding settlements since the previous bar.
        while (fi < cfg.funding.size() && cfg.funding[fi].first <= k.t) {
            if (inPos && cfg.funding[fi].first > cur.entryTime) {
                double pay = cur.qty * k.o * cfg.funding[fi].second * (cur.isLong ? 1.0 : -1.0);
                cur.funding += pay;
                cash -= pay;
            }
            ++fi;
        }
        // 1) Orders placed at the previous close fill at this open.
        if (inPos && pendingExit) closeTrade(i, k.o * (cur.isLong ? 1 - slip : 1 + slip), pendingExitReason.c_str());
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
                    cur.entrySignalBar = signalBar;
                    cur.entryTime = k.t;
                    cur.entry = entry;
                    cur.stop = st;
                    cur.initialStop = st;
                    cur.target = tg;
                    cur.qty = qty;
                    cur.unitRisk = qty * std::fabs(entry - st);
                    cash -= qty * entry * cfg.feeRate;
                    inPos = true;
                    unitQty = qty;
                    lastFill = entry;
                    stopDist = std::fabs(entry - st);
                    stepAmt = 0;
                    if (s.pyramid.units > 1) {
                        double a = ev.atr(s.pyramid.period, signalBar);
                        if (isNum(a) && a > 0) stepAmt = s.pyramid.step * a;
                    }
                }
            }
        }
        pendingEntry = 0;
        // 1b) A unit added at the previous close fills at this open; the whole stop follows it.
        if (inPos && pendingAdd) {
            bool L = cur.isLong;
            double px = k.o * (L ? 1 + slip : 1 - slip);
            double addQty = std::min(unitQty, cash * cfg.maxLeverage / px - cur.qty);
            if (addQty > 0 && (L ? k.o > cur.stop : k.o < cur.stop)) {  // no add into a gap past the stop
                cur.entry = (cur.entry * cur.qty + px * addQty) / (cur.qty + addQty);
                cur.qty += addQty;
                ++cur.units;
                cash -= addQty * px * cfg.feeRate;
                lastFill = px;
                double ns = L ? px - stopDist : px + stopDist;
                cur.stop = L ? std::max(cur.stop, ns) : std::min(cur.stop, ns);
            }
        }
        pendingAdd = false;

        // 2) Stop / target inside this bar (stop first when both are touched).
        if (inPos) {
            bool L = cur.isLong;
            bool gapStop = L ? k.o <= cur.stop : k.o >= cur.stop;
            bool hitStop = L ? k.l <= cur.stop : k.h >= cur.stop;
            bool hitTarget = cur.target > 0 && (L ? k.h >= cur.target : k.l <= cur.target);
            bool gapTarget = cur.target > 0 && (L ? k.o >= cur.target : k.o <= cur.target);
            const double ss = stopSlipAt(i);
            if (gapStop) closeTrade(i, k.o * (L ? 1 - ss : 1 + ss), "stop");
            else if (hitStop) closeTrade(i, cur.stop * (L ? 1 - ss : 1 + ss), "stop");
            else if (gapTarget && i > cur.entryBar) closeTrade(i, k.o, "target");
            else if (hitTarget) closeTrade(i, cur.target, "target");
        }

        // 3) On this candle's close: the signal bars it completed (one for
        //    ordinary or Heikin-Ashi candles; none or several Renko bricks; none
        //    or one volume candle).
        const size_t firstNew = sp;
        while (sp < nSig && ev.realIndex(sp) <= i) ++sp;
        if (sp > firstNew) {
            const size_t lastNew = sp - 1;
            if (inPos) {
                for (size_t b = firstNew; b <= lastNew; ++b) {
                    double ns = trailStop(s, ev, b, cur.isLong, cur.entry, cur.initialStop, cur.stop);
                    if (cur.isLong ? ns < k.c : ns > k.c) cur.stop = ns;  // never past the real price
                }
                const Group& ex = cur.isLong ? s.exitLong : s.exitShort;
                bool exitSignal = false;
                for (size_t b = firstNew; b <= lastNew && !ex.empty() && !exitSignal; ++b) exitSignal = ev.check(ex, b);
                if (exitSignal) {
                    pendingExit = true;
                    pendingExitReason = "signal";
                } else if (s.maxBars > 0 && static_cast<long>(lastNew) - static_cast<long>(cur.entrySignalBar) >= s.maxBars) {
                    pendingExit = true;
                    pendingExitReason = "time";
                } else if (stepAmt > 0 && cur.units < s.pyramid.units &&
                           (cur.isLong ? k.c >= lastFill + stepAmt : k.c <= lastFill - stepAmt)) {
                    pendingAdd = true;
                }
            } else if (i + 1 < n) {
                for (size_t b = firstNew; b <= lastNew; ++b) {
                    int sig = 0;
                    if (s.allowLong && ev.check(s.entryLong, b)) sig = 1;
                    else if (s.allowShort && ev.check(s.entryShort, b)) sig = -1;
                    if (sig != 0) {
                        pendingEntry = sig;
                        signalBar = b;
                    }
                }
            }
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

    r.all = segmentStats(r, 1, n, cfg);
    r.train = segmentStats(r, 1, r.splitBar, cfg);
    r.test = segmentStats(r, r.splitBar, n, cfg);
    // Development periods.
    int folds = std::max(1, cfg.folds);
    size_t devLen = r.splitBar > 1 ? r.splitBar - 1 : 0;
    for (int f = 0; f < folds; ++f) {
        size_t a = 1 + devLen * static_cast<size_t>(f) / static_cast<size_t>(folds);
        size_t b = 1 + devLen * static_cast<size_t>(f + 1) / static_cast<size_t>(folds);
        double net = segmentStats(r, a, b, cfg).netPct;
        r.foldNet.push_back(net);
        if (net > 0) ++r.foldsPositive;
    }
    // Normal pain, for the live watchdog.
    double cum = 0, peak = 0;
    int streak = 0;
    for (const auto& t : r.trades) {
        cum += t.r;
        peak = std::max(peak, cum);
        r.maxDrawdownR = std::max(r.maxDrawdownR, peak - cum);
        streak = t.pnl <= 0 ? streak + 1 : 0;
        r.maxLossStreak = std::max(r.maxLossStreak, streak);
    }
    applyGates(r, cfg);
    return r;
}

std::pair<size_t, size_t> barsCompletedAt(const Evaluator& ev, size_t realBar) {
    size_t n = ev.candles().size(), end = n;
    while (end > 0 && ev.realIndex(end - 1) > realBar) --end;
    size_t first = end;
    while (first > 0 && ev.realIndex(first - 1) == realBar) --first;
    return {first, end};
}

// ---- Validation -------------------------------------------------------------------

std::vector<Candle> shuffledBars(const std::vector<Candle>& c, unsigned seed) {
    std::vector<size_t> idx(c.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::mt19937 rng(seed);
    std::shuffle(idx.begin(), idx.end(), rng);
    std::vector<Candle> out(c.size());
    double px = c.empty() ? 0 : c.front().o;
    for (size_t k = 0; k < c.size(); ++k) {
        const Candle& src = c[idx[k]];
        double o = src.o > 0 ? src.o : 1;
        Candle& d = out[k];
        d.t = c[k].t;
        d.o = px;
        d.h = px * src.h / o;
        d.l = px * src.l / o;
        d.c = px * src.c / o;
        d.v = src.v;
        d.turnover = src.turnover;
        px = d.c;
    }
    return out;
}

double luckThreshold(const std::vector<Candle>& c, const std::vector<Spec>& lib, const Config& cfg, int shuffles,
                     unsigned seed, const BarSource& src) {
    Config plain = cfg;
    plain.funding.clear();
    double worstCase = 0;
    for (int k = 0; k < shuffles; ++k) {
        auto fake = shuffledBars(c, seed + static_cast<unsigned>(k) * 7919u);
        // The same kind of bars (Heikin-Ashi, Renko, volume) built from the shuffled prices.
        SignalSeries sig = src.plain() ? SignalSeries{} : makeSignalSeries(fake, src);
        Evaluator ev = src.plain() ? Evaluator(fake) : Evaluator(sig.bars, fake, sig.realIndex);
        double best = 0;
        for (const auto& s : lib) {
            Result r = run(s, ev, plain);
            if (r.train.trades >= cfg.minDevTrades) best = std::max(best, r.train.tStat);
        }
        worstCase = std::max(worstCase, best);
    }
    return worstCase;
}

Spec perturb(const Spec& s, std::mt19937& rng) {
    std::uniform_real_distribution<double> f(0.8, 1.25), small(0.92, 1.08);
    Spec v = s;
    // The same indicator settings must change the same way everywhere they appear.
    std::map<std::string, std::vector<double>> changed;
    auto nudge = [&](Operand& o) {
        if (o.kind == Operand::Kind::Value) {
            if (o.value != 0) o.value *= small(rng);
            return;
        }
        if (o.kind != Operand::Kind::Indicator) return;
        std::string key = o.id;
        for (double p : o.params) key += "," + std::to_string(p);
        auto it = changed.find(key);
        if (it == changed.end()) {
            std::vector<double> p = o.params;
            for (double& x : p) {
                bool integer = std::fabs(x - std::round(x)) < 1e-9;
                x = integer ? std::max(1.0, std::round(x * f(rng))) : x * f(rng);
            }
            it = changed.emplace(key, p).first;
        }
        o.params = it->second;
    };
    for (Group* g : {&v.entryLong, &v.entryShort, &v.exitLong, &v.exitShort})
        for (auto& c : g->conditions) {
            nudge(c.left);
            nudge(c.right);
        }
    if (v.stop.type == StopRule::Type::Line) nudge(v.stop.level);
    if (v.target.type == TargetRule::Type::Line) nudge(v.target.level);
    if (v.stop.value > 0) v.stop.value *= f(rng);
    if (v.target.value > 0) v.target.value *= f(rng);
    if (v.trail.value > 0) v.trail.value *= f(rng);
    return v;
}

void checkRobustness(const Spec& s, Evaluator& ev, const Config& cfg, Result& r, int variants, unsigned seed) {
    std::mt19937 rng(seed);
    std::vector<double> nets;
    int good = 0;
    for (int k = 0; k < variants; ++k) {
        Result v = run(perturb(s, rng), ev, cfg);
        nets.push_back(v.train.netPct);
        if (v.train.netPct > 0) ++good;
    }
    std::sort(nets.begin(), nets.end());
    r.robustShare = variants > 0 ? static_cast<double>(good) / variants : 0;
    r.robustMedian = nets.empty() ? 0 : nets[nets.size() / 2];
    r.robust = r.robustShare >= 0.625 && r.robustMedian > 0;
}

void applyGates(Result& r, const Config& cfg) {
    int needFolds = static_cast<int>(std::ceil(0.75 * std::max(1, cfg.folds)));
    r.passesDev = r.train.trades >= cfg.minDevTrades && r.train.netPct > 0 && r.foldsPositive >= needFolds &&
                  r.train.tStat > 0;
    r.beatsLuck = r.train.tStat > r.luckThreshold;
    r.holdoutOk = r.test.trades >= 2 && r.test.netPct > 0;
    r.validated = r.passesDev && r.beatsLuck && r.robustShare >= 0 && r.robust && r.holdoutOk;

    // Ranking uses the development data only.
    int level = 0;
    if (r.passesDev) level = 1;
    if (r.passesDev && r.beatsLuck) level = 2;
    if (level == 2 && r.robustShare >= 0) level = r.robust ? 3 : 1;
    // The t-statistic only orders strategies within a level. It is capped: with
    // two nearly identical trades it can be in the thousands and must never
    // outrank a strategy that passed more checks.
    r.rankKey = level * 1000.0 + std::clamp(r.train.tStat, -50.0, 50.0) - (r.train.trades < cfg.minDevTrades ? 500.0 : 0.0);

    // Verdict: the first check that failed, or why it passed.
    char buf[200];
    if (r.train.trades < cfg.minDevTrades) {
        std::snprintf(buf, sizeof(buf), "too few trades in development (%d, need %d)", r.train.trades, cfg.minDevTrades);
    } else if (r.train.netPct <= 0) {
        std::snprintf(buf, sizeof(buf), "lost money in development (%+.1f%%)", r.train.netPct);
    } else if (r.foldsPositive < needFolds) {
        std::snprintf(buf, sizeof(buf), "profitable in only %d of %d development periods", r.foldsPositive,
                      static_cast<int>(r.foldNet.size()));
    } else if (!r.beatsLuck) {
        std::snprintf(buf, sizeof(buf), "edge t=%.2f is below the luck bar %.2f (what shuffled prices reach)", r.train.tStat,
                      r.luckThreshold);
    } else if (r.robustShare < 0) {
        std::snprintf(buf, sizeof(buf), "passed development and luck checks (t=%.2f > %.2f); neighbours not checked",
                      r.train.tStat, r.luckThreshold);
    } else if (!r.robust) {
        std::snprintf(buf, sizeof(buf), "fragile: only %.0f%% of nudged settings were profitable", r.robustShare * 100);
    } else if (!r.holdoutOk) {
        std::snprintf(buf, sizeof(buf), "passed every development check but lost money (or barely traded) in the holdout");
    } else {
        std::snprintf(buf, sizeof(buf), "VALIDATED: %d/%d periods, t=%.2f > luck %.2f, %.0f%% of neighbours profitable, holdout %+.1f%%",
                      r.foldsPositive, static_cast<int>(r.foldNet.size()), r.train.tStat, r.luckThreshold,
                      r.robustShare * 100, r.test.netPct);
    }
    r.verdict = buf;
}

void rankCandidates(std::vector<Candidate>& v, Evaluator& ev, const Config& cfg, double luck, int robustTop) {
    for (auto& c : v) {
        c.result.luckThreshold = luck;
        applyGates(c.result, cfg);
    }
    auto byKey = [](const Candidate& a, const Candidate& b) { return a.result.rankKey > b.result.rankKey; };
    std::stable_sort(v.begin(), v.end(), byKey);
    int checked = 0;
    for (auto& c : v) {
        if (checked >= robustTop) break;
        if (!(c.result.passesDev && c.result.beatsLuck)) continue;
        if (c.result.robustShare < 0) checkRobustness(c.spec, ev, cfg, c.result);
        applyGates(c.result, cfg);
        ++checked;
    }
    std::stable_sort(v.begin(), v.end(), byKey);
}

double correlation(const std::vector<Candle>& a, const std::vector<Candle>& b, size_t lookback) {
    if (a.size() < 3 || b.size() < 3) return 0;
    std::map<double, double> bClose;
    for (const auto& k : b) bClose[k.t] = k.c;
    std::vector<double> x, y;
    size_t from = a.size() > lookback + 1 ? a.size() - lookback - 1 : 1;
    for (size_t i = from; i < a.size(); ++i) {
        auto cur = bClose.find(a[i].t), prev = bClose.find(a[i - 1].t);
        if (cur == bClose.end() || prev == bClose.end() || prev->second <= 0 || a[i - 1].c <= 0) continue;
        x.push_back(std::log(a[i].c / a[i - 1].c));
        y.push_back(std::log(cur->second / prev->second));
    }
    if (x.size() < 30) return 0;
    double mx = std::accumulate(x.begin(), x.end(), 0.0) / x.size(), my = std::accumulate(y.begin(), y.end(), 0.0) / y.size();
    double sxy = 0, sxx = 0, syy = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        sxy += (x[i] - mx) * (y[i] - my);
        sxx += (x[i] - mx) * (x[i] - mx);
        syy += (y[i] - my) * (y[i] - my);
    }
    return sxx > 0 && syy > 0 ? sxy / std::sqrt(sxx * syy) : 0;
}

double buyAndHoldPct(const std::vector<Candle>& c, size_t from, size_t to) {
    if (c.empty() || from >= c.size()) return 0;
    to = std::min(to, c.size() - 1);
    double a = c[from].o;
    return a > 0 ? (c[to].c - a) / a * 100.0 : 0;
}

}  // namespace cw::bt
