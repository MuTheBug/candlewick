#include "indicators/proof.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <queue>
#include <random>

#include "indicators/indicators.hpp"

namespace cw::proof {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kPi = 3.14159265358979323846;

constexpr int kAtrLength = 14;
constexpr int kVolLength = 50;     // residual variance EMA (noise band)
constexpr int kSlopeBars = 5;      // fair value slope window
constexpr int kErLength = 20;      // efficiency ratio window
constexpr int kVolumeLength = 20;  // average volume for salience and thrusts
constexpr int kCooldown = 5;       // bars before the same setup can fire again in the same direction
constexpr double kBandK = 1.0;     // noise band: fair value +- 1 typical residual
constexpr double kExtremeK = 2.2;  // stretched: beyond 2.2 typical residuals
// Trend state (slope in ATRs per bar, efficiency ratio 0..1), with hysteresis.
constexpr double kEnterSlope = 0.10, kLeaveSlope = 0.03, kEnterEr = 0.30;

bool ok(double v) { return std::isfinite(v); }
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

// Ehlers' two-pole SuperSmoother: a low-lag filter that removes the swings
// shorter than `period` bars.
Series superSmoother(const std::vector<Candle>& c, int period) {
    size_t n = c.size();
    Series f(n, kNaN);
    if (n == 0) return f;
    double a1 = std::exp(-std::sqrt(2.0) * kPi / period);
    double b1 = 2 * a1 * std::cos(std::sqrt(2.0) * kPi / period);
    double c2 = b1, c3 = -a1 * a1, c1 = 1 - c2 - c3;
    f[0] = c[0].c;
    if (n > 1) f[1] = c[1].c;
    for (size_t i = 2; i < n; ++i) f[i] = c1 * (c[i].c + c[i - 1].c) / 2 + c2 * f[i - 1] + c3 * f[i - 2];
    return f;
}

struct Running {
    int n = 0, wins = 0;
    double sum = 0, sum2 = 0;
    void add(double r) {
        ++n;
        wins += r > 0;
        sum += r;
        sum2 += r * r;
    }
    double mean() const { return n ? sum / n : 0; }
    double sd() const {
        if (n < 2) return 1.0;
        double m = mean();
        return std::sqrt(std::max(0.0, (sum2 - n * m * m) / (n - 1)));
    }
};

// The paper trade every signal gets: next bar's open, stop and target from
// the signal bar's ATR, out at the close of the last bar it may be held.
// Returns false while it has not finished by the end of the data.
bool simulate(const std::vector<Candle>& c, const Series& atr, size_t i, int dir, const Settings& s, double& outR,
              size_t& exitBar) {
    size_t n = c.size();
    if (i + 1 >= n || !ok(atr[i]) || atr[i] <= 0) return false;
    double entry = c[i + 1].o;
    double risk = s.stopAtr * atr[i];
    if (entry <= 0 || risk <= 0) return false;
    double stop = entry - dir * risk, target = entry + dir * s.targetR * risk;
    double cost = s.costPct / 100.0 * entry / risk;  // in R
    size_t last = i + static_cast<size_t>(std::max(1, s.maxHold));
    for (size_t j = i + 1; j < n && j <= last; ++j) {
        const Candle& k = c[j];
        bool L = dir > 0;
        if (j > i + 1) {  // a gap through a level fills at the open
            if (L ? k.o <= stop : k.o >= stop) { outR = (k.o - entry) * dir / risk - cost; exitBar = j; return true; }
            if (L ? k.o >= target : k.o <= target) { outR = (k.o - entry) * dir / risk - cost; exitBar = j; return true; }
        }
        bool hitStop = L ? k.l <= stop : k.h >= stop;
        bool hitTarget = L ? k.h >= target : k.l <= target;
        if (hitStop) { outR = -1.0 - cost; exitBar = j; return true; }  // both in one bar: assume the stop first
        if (hitTarget) { outR = s.targetR - cost; exitBar = j; return true; }
        if (j == last) { outR = (k.c - entry) * dir / risk - cost; exitBar = j; return true; }
    }
    return false;
}

std::string pct(double v) {
    char b[16];
    std::snprintf(b, sizeof(b), "%.0f%%", v * 100);
    return b;
}

std::string rText(double v) {
    char b[16];
    std::snprintf(b, sizeof(b), "%+.2fR", v);
    return b;
}

}  // namespace

const char* setupName(int setup) {
    switch (setup) {
        case Breakout: return "breakout";
        case Pullback: return "pullback";
        case Thrust: return "thrust";
        case Reversion: return "reversion";
        case TrendStart: return "trend start";
        default: return "signal";
    }
}

Output compute(const std::vector<Candle>& c, const Settings& sIn) {
    Settings s = sIn;
    s.fairLength = std::clamp(s.fairLength, 4, 500);
    s.maxHold = std::clamp(s.maxHold, 1, 500);
    s.coneBars = std::clamp(s.coneBars, 1, 200);
    const size_t n = c.size();
    Output o;
    o.fair.assign(n, kNaN);
    o.bandHi.assign(n, kNaN);
    o.bandLo.assign(n, kNaN);
    o.state.assign(n, 0);
    o.salience.assign(n, 0.5f);
    o.strength.assign(n, 0.0f);
    if (n < 3) {
        o.verdict = "Not enough bars yet.";
        return o;
    }

    const Series smooth = superSmoother(c, s.fairLength);
    const Series atr = ind::atr(c, kAtrLength);
    const size_t warm = static_cast<size_t>(std::max(s.fairLength, kAtrLength) + kSlopeBars);

    // ---- Fair value, noise band ----
    Series sigma(n, kNaN), hiX(n, kNaN), loX(n, kNaN);
    {
        const double alpha = 2.0 / (kVolLength + 1.0);
        double var = kNaN;
        for (size_t i = 0; i < n; ++i) {
            if (!ok(atr[i])) continue;
            double r = c[i].c - smooth[i];
            var = ok(var) ? var + alpha * (r * r - var) : std::pow(0.5 * atr[i], 2);
            double sd = std::max(std::sqrt(var), 0.2 * atr[i]);
            sigma[i] = sd;
            if (i + 1 >= static_cast<size_t>(s.fairLength)) {
                o.fair[i] = smooth[i];
                o.bandHi[i] = smooth[i] + kBandK * sd;
                o.bandLo[i] = smooth[i] - kBandK * sd;
                hiX[i] = smooth[i] + kExtremeK * sd;
                loX[i] = smooth[i] - kExtremeK * sd;
            }
        }
    }

    // ---- Trend state with hysteresis, its strength ----
    Series slope(n, kNaN), er(n, kNaN);
    {
        double path = 0;
        for (size_t i = 1; i < n; ++i) {
            path += std::fabs(c[i].c - c[i - 1].c);
            if (i > static_cast<size_t>(kErLength)) path -= std::fabs(c[i - kErLength].c - c[i - kErLength - 1].c);
            if (i >= static_cast<size_t>(kErLength))
                er[i] = path > 0 ? std::fabs(c[i].c - c[i - kErLength].c) / path : 0;
            if (i >= static_cast<size_t>(kSlopeBars) && ok(atr[i]) && atr[i] > 0 && ok(o.fair[i]) &&
                ok(o.fair[i - kSlopeBars]))
                slope[i] = (o.fair[i] - o.fair[i - kSlopeBars]) / (kSlopeBars * atr[i]);
        }
        int st = 0;
        for (size_t i = 0; i < n; ++i) {
            if (i < warm || !ok(slope[i]) || !ok(er[i]) || !ok(o.fair[i])) { o.state[i] = 0; continue; }
            double d = slope[i], e = er[i], px = c[i].c;
            bool up = d > kEnterSlope && e > kEnterEr && px > o.fair[i];
            bool down = d < -kEnterSlope && e > kEnterEr && px < o.fair[i];
            if (st > 0) {
                if (down) st = -1;
                else if (d < kLeaveSlope || px < o.bandLo[i]) st = 0;
            } else if (st < 0) {
                if (up) st = 1;
                else if (d > -kLeaveSlope || px > o.bandHi[i]) st = 0;
            } else {
                st = up ? 1 : down ? -1 : 0;
            }
            o.state[i] = static_cast<int8_t>(st);
            o.strength[i] = static_cast<float>(clamp01(std::fabs(d) / 0.25) * clamp01(e / 0.5));
        }
    }

    // ---- Salience: how much each candle says ----
    Series avgVol(n, kNaN);
    {
        double sum = 0;
        for (size_t i = 0; i < n; ++i) {
            // Average of the kVolumeLength candles before this one.
            if (i >= static_cast<size_t>(kVolumeLength)) avgVol[i] = sum / kVolumeLength;
            sum += c[i].v;
            if (i >= static_cast<size_t>(kVolumeLength)) sum -= c[i - kVolumeLength].v;
        }
        for (size_t i = 1; i < n; ++i) {
            double a = ok(atr[i - 1]) && atr[i - 1] > 0 ? atr[i - 1] : (ok(atr[i]) ? atr[i] : 0);
            if (a <= 0) continue;
            double body = std::fabs(c[i].c - c[i].o) / a;
            double vol = ok(avgVol[i]) && avgVol[i] > 0 ? c[i].v / avgVol[i] : 1.0;
            bool outside = ok(o.bandHi[i]) && (c[i].c > o.bandHi[i] || c[i].c < o.bandLo[i]);
            double sal = 0.15 + 0.5 * clamp01(body / 1.2) + 0.2 * clamp01(vol - 1.0) + 0.15 * (outside ? 1 : 0);
            o.salience[i] = static_cast<float>(clamp01(sal));
        }
    }

    // ---- Signals ----
    int lastFired[kSetups][2];
    for (auto& a : lastFired) a[0] = a[1] = -1000000;
    auto fire = [&](size_t i, int dir, int setup) {
        int& last = lastFired[setup][dir > 0 ? 0 : 1];
        if (static_cast<long>(i) - last < kCooldown) return;
        last = static_cast<int>(i);
        Signal g;
        g.bar = i;
        g.dir = dir;
        g.setup = setup;
        double risk = s.stopAtr * atr[i];
        g.entry = c[i].c;
        g.stop = g.entry - dir * risk;
        g.target = g.entry + dir * s.targetR * risk;
        g.done = simulate(c, atr, i, dir, s, g.outcomeR, g.exitBar);
        o.signals.push_back(g);
    };
    for (size_t i = std::max<size_t>(warm, 1); i < n; ++i) {
        if (!ok(atr[i]) || atr[i] <= 0 || !ok(o.fair[i]) || !ok(o.fair[i - 1])) continue;
        const Candle& k = c[i];
        const Candle& p = c[i - 1];
        const int st = o.state[i], prevSt = o.state[i - 1];
        const double a = ok(atr[i - 1]) && atr[i - 1] > 0 ? atr[i - 1] : atr[i];
        // Breakout: the close leaves the noise band.
        if (k.c > o.bandHi[i] && p.c <= o.bandHi[i - 1] && st >= 0) fire(i, +1, Breakout);
        if (k.c < o.bandLo[i] && p.c >= o.bandLo[i - 1] && st <= 0) fire(i, -1, Breakout);
        // Pullback: in a trend, the bar dips to fair value and closes back in the trend's direction.
        if (st > 0 && prevSt > 0 && k.l <= o.fair[i] && k.c > o.fair[i] && k.c > k.o) fire(i, +1, Pullback);
        if (st < 0 && prevSt < 0 && k.h >= o.fair[i] && k.c < o.fair[i] && k.c < k.o) fire(i, -1, Pullback);
        // Thrust: a big candle that closes near its extreme on above-average volume.
        double range = k.h - k.l;
        bool busy = !ok(avgVol[i]) || avgVol[i] <= 0 || k.v >= 1.3 * avgVol[i];
        if (range > 0 && busy) {
            if (k.c - k.o >= 1.2 * a && (k.c - k.l) / range >= 0.75) fire(i, +1, Thrust);
            if (k.o - k.c >= 1.2 * a && (k.h - k.c) / range >= 0.75) fire(i, -1, Thrust);
        }
        // Reversion: in a market without a trend, price comes back from a stretch.
        if (st == 0 && ok(loX[i - 1]) && p.c < loX[i - 1] && k.c >= loX[i] && k.c > k.o) fire(i, +1, Reversion);
        if (st == 0 && ok(hiX[i - 1]) && p.c > hiX[i - 1] && k.c <= hiX[i] && k.c < k.o) fire(i, -1, Reversion);
        // Trend start: the state turns up or down.
        if (st > 0 && prevSt <= 0) fire(i, +1, TrendStart);
        if (st < 0 && prevSt >= 0) fire(i, -1, TrendStart);
    }

    // ---- Evidence, walk-forward: only paper trades finished by the signal bar count ----
    {
        using Done = std::pair<size_t, double>;  // exit bar, result in R
        struct Key {
            std::priority_queue<Done, std::vector<Done>, std::greater<Done>> pending;
            Running stats;
        };
        Key keys[kSetups][2];
        for (Signal& g : o.signals) {
            Key& key = keys[g.setup][g.dir > 0 ? 0 : 1];
            while (!key.pending.empty() && key.pending.top().first <= g.bar) {
                key.stats.add(key.pending.top().second);
                key.pending.pop();
            }
            const Running& r = key.stats;
            g.samples = r.n;
            g.winRate = r.n ? static_cast<double>(r.wins) / r.n : 0;
            g.avgR = r.mean();
            if (r.n >= 2) {
                double shrunk = r.sum / (r.n + std::max(0.0, s.priorTrades));
                double sd = std::max(r.sd(), 0.3);
                g.t = shrunk * std::sqrt(static_cast<double>(r.n)) / sd;
            }
            g.strong = r.n >= s.minSamples && g.t >= s.strongT;
            if (g.done) key.pending.push({g.exitBar, g.outcomeR});
        }
    }

    // ---- Ledger: what the strong signals did afterwards (one per bar and direction) ----
    {
        Running r;
        size_t lastBar = static_cast<size_t>(-1);
        int lastDir = 0;
        for (const Signal& g : o.signals) {
            if (!g.strong) continue;
            if (g.bar == lastBar && g.dir == lastDir) continue;
            lastBar = g.bar;
            lastDir = g.dir;
            ++o.ledger.signals;
            if (g.done) r.add(g.outcomeR);
            else ++o.ledger.open;
        }
        o.ledger.wins = r.wins;
        o.ledger.avgR = r.mean();
        o.ledger.t = r.n >= 2 ? r.mean() * std::sqrt(static_cast<double>(r.n)) / std::max(r.sd(), 0.3) : 0;
    }

    // ---- Cone: where price is likely to be over the next bars ----
    {
        const size_t K = static_cast<size_t>(s.coneBars);
        // Volatility of log returns: a fast EWMA blended with a slow one.
        double fast = kNaN, slow = kNaN;
        const double lf = 0.94, ls = 0.995;
        Series vol(n, kNaN);
        for (size_t i = 1; i < n; ++i) {
            if (c[i - 1].c <= 0 || c[i].c <= 0) continue;
            double r = std::log(c[i].c / c[i - 1].c);
            fast = ok(fast) ? lf * fast + (1 - lf) * r * r : r * r;
            slow = ok(slow) ? ls * slow + (1 - ls) * r * r : r * r;
            if (i >= 30) vol[i] = std::sqrt(0.5 * fast + 0.5 * slow);
        }
        // Drift: the average move over K bars that followed the same state in
        // the past, shrunk toward zero (30 imaginary flat outcomes), never more
        // than one standard deviation of the K-bar move.
        double fwdSum[3] = {0, 0, 0};
        int fwdN[3] = {0, 0, 0};
        auto driftK = [&](int st, double sdK) {
            int k = st + 1;
            return std::clamp(fwdSum[k] / (fwdN[k] + 30.0), -sdK, sdK);
        };
        // The width comes from this series' own history (conformal calibration):
        // how far, in standard deviations, price actually ended up K bars after
        // each past bar. Fat tails and volatility clustering widen it by
        // themselves. Until there is enough history, normal quantiles are used.
        constexpr int kBins = 480;
        constexpr double kZMax = 8.0;
        std::vector<int> hist(kBins, 0);
        int histN = 0;
        auto quantile = [&](double q, double normal) {
            if (histN < 30) return normal;
            int need = static_cast<int>(std::ceil(q * histN)), cum = 0;
            double emp = kZMax;
            for (int b = 0; b < kBins; ++b) {
                cum += hist[b];
                if (cum >= need) { emp = (b + 1) * kZMax / kBins; break; }
            }
            return (histN * emp + 30 * normal) / (histN + 30.0);  // a little toward normal while history is short
        };
        Series muAt(n, kNaN), sdAt(n, kNaN), q50At(n, kNaN), q90At(n, kNaN);
        int tests = 0, in50 = 0, in90 = 0;
        for (size_t i = warm; i < n; ++i) {
            // The window that started K bars ago ends at this bar: it is now known.
            if (i >= K + warm) {
                size_t j = i - K;
                if (c[j].c > 0 && c[i].c > 0) {
                    double move = std::log(c[i].c / c[j].c);
                    fwdSum[o.state[j] + 1] += move;
                    ++fwdN[o.state[j] + 1];
                    double z = (ok(sdAt[j]) && sdAt[j] > 0) ? std::fabs(move - muAt[j]) / sdAt[j] : kNaN;
                    if (z >= 0) {  // not NaN
                        // Did the cone drawn at bar j, from what was known then, hold the price?
                        ++tests;
                        in50 += z <= q50At[j];
                        in90 += z <= q90At[j];
                        // A near-flat market can make z huge: clamp before the cast, never a bad bin.
                        ++hist[static_cast<int>(std::min(z / kZMax * kBins, kBins - 1.0))];
                        ++histN;
                    }
                }
            }
            if (ok(vol[i]) && vol[i] > 0) {
                sdAt[i] = vol[i] * std::sqrt(static_cast<double>(K));
                muAt[i] = driftK(o.state[i], sdAt[i]);
                q50At[i] = quantile(0.5, 0.674);
                q90At[i] = quantile(0.9, 1.645);
            }
        }
        o.coneTests = tests;
        o.cone50Hit = tests ? static_cast<double>(in50) / tests : 0;
        o.cone90Hit = tests ? static_cast<double>(in90) / tests : 0;
        const size_t last = n - 1;
        if (ok(sdAt[last]) && c[last].c > 0) {
            o.volPerBar = vol[last];
            o.driftPerBar = muAt[last] / K;
            const double q50 = q50At[last], q90 = q90At[last], px = c[last].c;
            for (size_t k = 1; k <= K; ++k) {
                double sd = vol[last] * std::sqrt(static_cast<double>(k));
                double mu = o.driftPerBar * k;
                o.coneMid.push_back(px * std::exp(mu));
                o.cone50Lo.push_back(px * std::exp(mu - q50 * sd));
                o.cone50Hi.push_back(px * std::exp(mu + q50 * sd));
                o.cone90Lo.push_back(px * std::exp(mu - q90 * sd));
                o.cone90Hi.push_back(px * std::exp(mu + q90 * sd));
            }
        }
    }

    // ---- Verdict in plain words ----
    {
        const size_t last = n - 1;
        const int st = o.state[last];
        const double px = c[last].c;
        std::string v;
        if (last < warm || !ok(o.fair[last])) {
            v = "Warming up: the chart needs more bars to measure the trend.";
        } else {
            int clarity = static_cast<int>(std::lround(o.strength[last] * 100));
            bool above = px > o.bandHi[last], below = px < o.bandLo[last];
            if (st > 0)
                v = "Uptrend, " + std::to_string(clarity) + "% clear. " +
                    (above ? "Price is stretched above its noise band." : "Price holds above fair value.");
            else if (st < 0)
                v = "Downtrend, " + std::to_string(clarity) + "% clear. " +
                    (below ? "Price is stretched below its noise band." : "Price holds below fair value.");
            else
                v = above   ? "No trend yet: price just left the noise band upward."
                    : below ? "No trend yet: price just left the noise band downward."
                            : "No trend: price is moving inside the noise band. Most moves here are noise.";
        }
        const Signal* lastStrong = nullptr;
        for (auto it = o.signals.rbegin(); it != o.signals.rend(); ++it)
            if (it->strong) { lastStrong = &*it; break; }
        if (lastStrong) {
            size_t ago = last - lastStrong->bar;
            v += std::string(" Last strong signal: ") + (lastStrong->dir > 0 ? "long " : "short ") +
                 setupName(lastStrong->setup) + ", " +
                 (ago == 0 ? std::string("on this bar") : std::to_string(ago) + (ago == 1 ? " bar ago" : " bars ago")) +
                 " (it had won " + pct(lastStrong->winRate) + " of " + std::to_string(lastStrong->samples) +
                 " times before, " + rText(lastStrong->avgR) + " on average).";
        } else {
            v += " No strong signal: no setup has a clear winning record on this market and timeframe yet.";
        }
        o.verdict = v;
    }
    return o;
}

Series strongSignalSeries(const Output& o, size_t n) {
    Series out(n, 0.0);
    std::vector<double> bestT(n, -1e9);
    for (const Signal& g : o.signals) {
        if (!g.strong || g.bar >= n) continue;
        if (g.t > bestT[g.bar]) {
            bestT[g.bar] = g.t;
            out[g.bar] = g.dir;
        }
    }
    return out;
}

Luck luckBaseline(const std::vector<Candle>& c, const Settings& s, int runs, unsigned seed) {
    Luck out;
    if (c.size() < 50 || runs <= 0) return out;
    Running r;
    int strong = 0;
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
            double o = src.o > 0 ? src.o : 1;
            Candle& d = fake[i];
            d.t = c[i].t;
            d.o = px;
            d.h = px * src.h / o;
            d.l = px * src.l / o;
            d.c = px * src.c / o;
            d.v = src.v;
            d.turnover = src.turnover;
            px = d.c;
        }
        Output o = compute(fake, s);
        strong += o.ledger.signals;
        size_t lastBar = static_cast<size_t>(-1);
        int lastDir = 0;
        for (const Signal& g : o.signals) {  // the same one-per-bar-and-direction count as the ledger
            if (!g.strong || (g.bar == lastBar && g.dir == lastDir)) continue;
            lastBar = g.bar;
            lastDir = g.dir;
            if (g.done) r.add(g.outcomeR);
        }
        ++out.runs;
    }
    out.strongPer1000 = 1000.0 * strong / (static_cast<double>(c.size()) * out.runs);
    out.finished = r.n;
    out.wins = r.wins;
    out.avgR = r.mean();
    return out;
}

}  // namespace cw::proof
