#include "indicators/tide.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <numeric>
#include <queue>
#include <random>

namespace cw::tide {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr int kWarm = 20;  // returns seen before the volatility estimate is trusted

bool ok(double v) { return std::isfinite(v); }

struct Running {
    int n = 0, wins = 0;
    double sum = 0, sum2 = 0, pct = 0;
    void add(double z, double p) {
        ++n;
        wins += p > 0;
        sum += z;
        sum2 += z * z;
        pct += p;
    }
    double mean() const { return n ? sum / n : 0; }
    double avgPct() const { return n ? pct / n : 0; }
    double sd() const {
        if (n < 2) return 1.0;
        double m = mean();
        return std::sqrt(std::max(0.0, (sum2 - n * m * m) / (n - 1)));
    }
    // mean / standard error, with a floor on the spread so two lucky results are not "proof"
    double t() const { return n >= 2 ? mean() * std::sqrt(static_cast<double>(n)) / std::max(sd(), 0.3) : 0; }
};

// z[i]: the move of bar i (close to close, log) over the volatility known before it.
// after[i]: the volatility known once bar i has closed. Both NaN while warming up.
void normalized(const std::vector<Candle>& c, int halfLife, std::vector<double>& z, std::vector<double>& after) {
    const size_t n = c.size();
    z.assign(n, kNaN);
    after.assign(n, kNaN);
    const double lam = std::pow(0.5, 1.0 / std::max(2, halfLife));
    double var = 0, sum = 0;
    int seen = 0;
    for (size_t i = 1; i < n; ++i) {
        if (!(c[i - 1].c > 0) || !(c[i].c > 0)) {
            if (seen >= kWarm) after[i] = std::sqrt(var);
            continue;
        }
        const double r = std::log(c[i].c / c[i - 1].c);
        if (seen >= kWarm) {
            const double sd = std::max(std::sqrt(var), 1e-6);
            z[i] = std::clamp(r / sd, -6.0, 6.0);
        }
        double r2 = r * r;
        if (seen < kWarm) {
            sum += r2;
            ++seen;
            var = sum / seen;
        } else {
            if (var > 0) r2 = std::min(r2, 36 * var);  // one wild bar cannot set the scale for weeks
            var = lam * var + (1 - lam) * r2;
        }
        if (seen >= kWarm) after[i] = std::max(std::sqrt(var), 1e-6);
    }
}

std::string pct(double v, bool sign = true) {
    char b[24];
    std::snprintf(b, sizeof(b), sign ? "%+.2f%%" : "%.2f%%", v);
    return b;
}

std::string ago(size_t bars) {
    if (bars == 0) return "on this bar";
    return std::to_string(bars) + (bars == 1 ? " bar ago" : " bars ago");
}

}  // namespace

std::string scaleText(int bars, double barSeconds) {
    if (!(barSeconds > 0)) return std::to_string(bars) + (bars == 1 ? " bar" : " bars");
    const double s = bars * barSeconds;
    char b[24];
    if (s < 2 * 3600.0) std::snprintf(b, sizeof(b), "%ldm", std::lround(s / 60));
    else if (s < 48 * 3600.0) std::snprintf(b, sizeof(b), "%ldh", std::lround(s / 3600));
    else if (s < 14 * 86400.0) std::snprintf(b, sizeof(b), "%ldd", std::lround(s / 86400));
    else if (s < 60 * 86400.0) std::snprintf(b, sizeof(b), "%ldw", std::lround(s / (7 * 86400.0)));
    else if (s < 730 * 86400.0) std::snprintf(b, sizeof(b), "%ldmo", std::lround(s / (30.44 * 86400.0)));
    else std::snprintf(b, sizeof(b), "%.1fy", s / (365.25 * 86400.0));
    return b;
}

const char* zWord(double z) {
    double a = std::fabs(z);
    return a < 1 ? "noise" : a < 2 ? "leaning" : a < 3 ? "clear" : "very clear";
}

Output compute(const std::vector<Candle>& c, const Settings& sIn, double barSeconds, bool lastForming) {
    Settings s = sIn;
    s.hold = std::clamp(s.hold, 1, 500);
    s.turnAt = std::clamp(s.turnAt, 0.1, 1.0);
    s.rearmAt = std::clamp(s.rearmAt, 0.0, s.turnAt);
    const size_t n = c.size();
    Output o;
    for (auto& row : o.z) row.assign(n, std::numeric_limits<float>::quiet_NaN());
    o.strength.assign(n, kNaN);
    o.bar.assign(n, std::numeric_limits<float>::quiet_NaN());
    if (n < 3) {
        o.verdict = "Not enough bars yet.";
        return o;
    }

    std::vector<double> z, sigAfter;
    normalized(c, s.volHalfLife, z, sigAfter);
    for (size_t i = 0; i < n; ++i)
        if (ok(z[i])) o.bar[i] = static_cast<float>(z[i]);

    // ---- Spectrum: the trend over each scale, in noise units ----
    size_t firstValid = n;
    for (size_t i = 0; i < n; ++i)
        if (ok(z[i])) { firstValid = i; break; }
    std::vector<double> cs(n + 1, 0.0);
    for (size_t i = 0; i < n; ++i) cs[i + 1] = cs[i] + (ok(z[i]) ? z[i] : 0.0);
    for (int k = 0; k < kScales; ++k) {
        const size_t L = static_cast<size_t>(kScaleBars[k]);
        const double root = std::sqrt(static_cast<double>(L));
        for (size_t i = firstValid; i < n; ++i) {
            if (i + 1 < firstValid + L) continue;
            o.z[k][i] = static_cast<float>((cs[i + 1] - cs[i + 1 - L]) / root);
        }
    }
    for (size_t i = 0; i < n; ++i) {
        if (!ok(o.z[kStrengthLast][i])) continue;
        double sum = 0;
        for (int k = kStrengthFirst; k <= kStrengthLast; ++k) sum += std::clamp(o.z[k][i] / 2.0, -1.0, 1.0);
        o.strength[i] = sum / (kStrengthLast - kStrengthFirst + 1);
    }

    // ---- Turns, each with its own paper trade ----
    const size_t lastClosed = lastForming ? n - 2 : n - 1;
    auto fire = [&](size_t i, int dir) {
        Signal g;
        g.bar = i;
        g.dir = dir;
        g.strength = o.strength[i];
        g.entry = c[i].c;
        const size_t exitAt = i + static_cast<size_t>(s.hold);
        if (exitAt <= lastClosed && c[i + 1].o > 0 && c[exitAt].c > 0 && ok(sigAfter[i])) {
            const double entry = c[i + 1].o, exit = c[exitAt].c;
            g.done = true;
            g.exitBar = exitAt;
            g.outcomePct = dir * (exit / entry - 1) * 100 - s.costPct;
            g.outcomeZ = (dir * std::log(exit / entry) - s.costPct / 100) / (sigAfter[i] * std::sqrt(static_cast<double>(s.hold)));
        }
        o.signals.push_back(g);
    };
    {
        bool armedUp = false, armedDn = false;
        for (size_t i = 0; i <= lastClosed && i < n; ++i) {
            const double v = o.strength[i];
            if (!ok(v)) continue;
            if (armedUp && v >= s.turnAt) { fire(i, +1); armedUp = false; }
            if (armedDn && v <= -s.turnAt) { fire(i, -1); armedDn = false; }
            if (v < s.rearmAt) armedUp = true;
            if (v > -s.rearmAt) armedDn = true;
        }
    }

    // ---- Evidence, walk-forward: only turns finished by the signal bar count ----
    {
        struct Done {
            size_t exitBar;
            double z, pct;
            bool operator>(const Done& d) const { return exitBar > d.exitBar; }
        };
        struct Key {
            std::priority_queue<Done, std::vector<Done>, std::greater<Done>> pending;
            Running stats;
        } keys[2];
        for (Signal& g : o.signals) {
            Key& key = keys[g.dir > 0 ? 0 : 1];
            while (!key.pending.empty() && key.pending.top().exitBar <= g.bar) {
                key.stats.add(key.pending.top().z, key.pending.top().pct);
                key.pending.pop();
            }
            const Running& r = key.stats;
            g.samples = r.n;
            g.wins = r.wins;
            g.avgPct = r.avgPct();
            if (r.n >= 2) {
                double shrunk = r.sum / (r.n + std::max(0.0, s.priorTrades));
                g.t = shrunk * std::sqrt(static_cast<double>(r.n)) / std::max(r.sd(), 0.3);
            }
            g.strong = r.n >= s.minSamples && g.t >= s.strongT;
            if (g.done) key.pending.push({g.exitBar, g.outcomeZ, g.outcomePct});
        }
    }

    // ---- Records ----
    {
        Running all, strong, up, down;
        for (const Signal& g : o.signals) {
            ++o.all.signals;
            if (g.strong) ++o.strong.signals;
            (g.dir > 0 ? o.up : o.down).signals++;
            if (!g.done) continue;
            all.add(g.outcomeZ, g.outcomePct);
            if (g.strong) strong.add(g.outcomeZ, g.outcomePct);
            (g.dir > 0 ? up : down).add(g.outcomeZ, g.outcomePct);
        }
        auto fill = [](Record& rec, const Running& r) {
            rec.finished = r.n;
            rec.wins = r.wins;
            rec.avgPct = r.avgPct();
            rec.t = r.t();
        };
        fill(o.all, all);
        fill(o.strong, strong);
        fill(o.up, up);
        fill(o.down, down);
        if (o.all.finished >= s.minSamples) o.tendency = o.all.t >= 2 ? 1 : o.all.t <= -2 ? -1 : 0;
    }

    // ---- Verdict in plain words ----
    {
        const size_t last = n - 1;
        const double v = o.strength[last];
        auto when = [&](int k) { return scaleText(kScaleBars[k], barSeconds); };
        std::string out;
        if (!ok(v)) {
            out = "Warming up: Tide needs about " + std::to_string(kScaleBars[kStrengthLast] + kWarm + 1) +
                  " bars to measure every time scale.";
        } else {
            if (v >= 0.6)
                out = "Rising tide: the trend is up at almost every scale from " + when(kStrengthFirst) + " to " +
                      when(kStrengthLast) + ".";
            else if (v >= 0.3) out = "The tide is rising: most scales lean up.";
            else if (v <= -0.6)
                out = "Falling tide: the trend is down at almost every scale from " + when(kStrengthFirst) + " to " +
                      when(kStrengthLast) + ".";
            else if (v <= -0.3) out = "The tide is falling: most scales lean down.";
            else out = "Slack water: at most scales the moves are no bigger than noise.";
            // Where the move stands clearly out of the noise (|z| >= 2), each way.
            int upLo = -1, upHi = -1, dnLo = -1, dnHi = -1;
            for (int k = 0; k < kScales; ++k) {
                const double zk = o.z[k][last];
                if (!ok(zk) || std::fabs(zk) < 2) continue;
                int& lo = zk > 0 ? upLo : dnLo;
                int& hi = zk > 0 ? upHi : dnHi;
                if (lo < 0) lo = k;
                hi = k;
            }
            auto span = [&](int lo, int hi) {
                return lo == hi ? "over the last " + when(lo) : "over " + when(lo) + " to " + when(hi);
            };
            std::string clear;
            if (upLo >= 0) clear = "up " + span(upLo, upHi);
            if (dnLo >= 0) clear += (clear.empty() ? "" : ", ") + std::string("down ") + span(dnLo, dnHi);
            if (!clear.empty()) out += " Beyond noise: " + clear + ".";
            else if (std::fabs(v) < 0.3) out += " No time scale shows a move bigger than noise right now.";
            // A short-term move against the tide that is not already listed above.
            const double z0 = ok(o.z[0][last]) ? o.z[0][last] : 0.0, z1 = ok(o.z[1][last]) ? o.z[1][last] : 0.0;
            if (v >= 0.3 && std::min(z0, z1) <= -1.5 && dnLo != 0) out += " The last few bars pull back against it.";
            if (v <= -0.3 && std::max(z0, z1) >= 1.5 && upLo != 0) out += " The last few bars bounce against it.";
        }
        if (!o.signals.empty()) {
            const Signal& g = o.signals.back();
            out += std::string(" Last turn: ") + (g.dir > 0 ? "up" : "down") + ", " + ago(last - g.bar) + ".";
            if (g.strong)
                out += " It was strong: turns that way had gone the right way " + std::to_string(g.wins) + " of " +
                       std::to_string(g.samples) + " times before (" + pct(g.avgPct) + " on average after costs).";
        }
        const Record& a = o.all;
        const std::string hold = std::to_string(s.hold) + (s.hold == 1 ? " bar" : " bars");
        if (a.finished < s.minSamples) {
            if (ok(v))
                out += " Too few finished turns here to tell whether they carry on (" + std::to_string(a.finished) + " so far).";
        } else if (o.tendency > 0) {
            out += " Here, turns have tended to carry on: " + std::to_string(a.wins) + " of " + std::to_string(a.finished) +
                   " went the right way after " + hold + ".";
        } else if (o.tendency < 0) {
            out += " Here, turns have tended to snap back: only " + std::to_string(a.wins) + " of " +
                   std::to_string(a.finished) + " went the right way after " + hold + ".";
        } else {
            out += " Here, turns have been no better than a coin flip so far: " + std::to_string(a.wins) + " of " +
                   std::to_string(a.finished) + " went the right way after " + hold + ".";
        }
        o.verdict = out;
    }
    return o;
}

std::vector<double> turnSeries(const Output& o, size_t n, bool strongOnly) {
    std::vector<double> out(n, 0.0);
    for (const Signal& g : o.signals)
        if (g.bar < n && (!strongOnly || g.strong)) out[g.bar] = g.dir;
    return out;
}

Luck luckBaseline(const std::vector<Candle>& c, const Settings& s, int runs, unsigned seed) {
    Luck out;
    if (c.size() < 200 || runs <= 0) return out;
    Running r;
    int turns = 0, strong = 0;
    for (int k = 0; k < runs; ++k) {
        // Each bar keeps its own shape relative to its open; the order is random.
        std::vector<size_t> idx(c.size());
        std::iota(idx.begin(), idx.end(), 0);
        std::mt19937 rng(seed + static_cast<unsigned>(k) * 7919u);
        std::shuffle(idx.begin(), idx.end(), rng);
        std::vector<Candle> fake(c.size());
        double px = c.front().o > 0 ? c.front().o : 1;
        for (size_t i = 0; i < c.size(); ++i) {
            const Candle& src = c[idx[i]];
            double op = src.o > 0 ? src.o : 1;
            Candle& d = fake[i];
            d.t = c[i].t;
            d.o = px;
            d.h = px * src.h / op;
            d.l = px * src.l / op;
            d.c = px * src.c / op;
            d.v = src.v;
            d.turnover = src.turnover;
            px = d.c;
        }
        Output o = compute(fake, s);
        turns += o.all.signals;
        strong += o.strong.signals;
        for (const Signal& g : o.signals)
            if (g.done) r.add(g.outcomeZ, g.outcomePct);
        ++out.runs;
    }
    const double bars = static_cast<double>(c.size()) * out.runs;
    out.turnsPer1000 = 1000.0 * turns / bars;
    out.strongPer1000 = 1000.0 * strong / bars;
    out.finished = r.n;
    out.wins = r.wins;
    out.avgPct = r.avgPct();
    return out;
}

}  // namespace cw::tide
