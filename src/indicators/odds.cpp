#include "indicators/odds.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <limits>

#include "indicators/compass.hpp"

namespace cw::odds {

namespace {

constexpr float kNaNf = std::numeric_limits<float>::quiet_NaN();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// The chance model, fitted on Binance futures 1h bars of 8 coins, 2020-2023 (logistic
// regression on the tenths of each reading; the first tenth is the reference).
// Readings in order: trend, pos7d, z4, zDay, volRel, noiseRatio, z1.
constexpr double kCuts[7][9] = {
    {-0.907766, -0.605324, -0.380885, -0.165317, 0.0527979, 0.275488, 0.50793, 0.773443, 1.14882},
    {0.163793, 0.253545, 0.342657, 0.432254, 0.522659, 0.617187, 0.71008, 0.794959, 0.877329},
    {-1.06601, -0.618463, -0.357531, -0.160271, 0.0120604, 0.185642, 0.385066, 0.644348, 1.09357},
    {-1.1328, -0.684449, -0.398037, -0.175932, 0.0159694, 0.207914, 0.438237, 0.739925, 1.22804},
    {0.364635, 0.462345, 0.550779, 0.644616, 0.751118, 0.884186, 1.06502, 1.34599, 1.915},
    {0.538204, 0.639086, 0.720394, 0.795165, 0.870101, 0.95243, 1.05171, 1.17954, 1.39278},
    {-1.05128, -0.618356, -0.366366, -0.16878, 0.00980319, 0.190923, 0.384832, 0.638121, 1.06185},
};
constexpr double kLongBias = 1.43245;
constexpr double kLong[7][9] = {
    {0.137691, 0.218035, 0.133043, 0.0398726, 0.136204, 0.199413, 0.121594, 0.13353, 0.158895},
    {-0.00355352, 0.0438719, 0.0676347, 0.183734, 0.201289, 0.185611, 0.187444, 0.108564, 0.0939203},
    {0.00960637, -0.0033664, -0.00918775, 0.00606837, 0.00338205, -0.0320013, -0.00598375, 0.000344537, 0.0999188},
    {0.0617674, -0.0481337, -0.140687, -0.172923, -0.20569, -0.151642, -0.160716, -0.117523, -0.115631},
    {-0.0784396, -0.0889519, -0.087257, -0.10096, -0.115129, -0.148553, -0.123803, -0.139265, -0.128446},
    {0.00587693, -0.00476636, 0.0150048, 0.143842, 0.105612, 0.119489, 0.228058, 0.241122, 0.222981},
    {-0.0396321, -0.0259257, -0.0595162, -0.0518139, -0.0391189, -0.0481056, -0.0350843, -0.0471038, -0.032252},
};
constexpr double kShortBias = 2.05333;
constexpr double kShort[7][9] = {
    {0.0186503, 0.0499147, -0.0365346, -0.117304, -0.249738, -0.174622, -0.270476, -0.238038, -0.249679},
    {0.100408, 0.0935931, 0.0528901, 0.15327, 0.142416, 0.159042, 0.077533, 0.165361, 0.182402},
    {-0.0141361, -0.0456149, -0.00563942, -0.0265432, -0.0607529, -0.0484752, -0.0807629, -0.0898085, -0.156526},
    {-0.04095, -0.0798724, -0.0820503, -0.033933, 0.00865763, 0.0145405, 0.0446451, 0.086881, 0.0598652},
    {-0.0055759, -0.0398155, -0.0963964, -0.102219, -0.117758, -0.148936, -0.155027, -0.137746, -0.175412},
    {-0.200294, -0.142605, -0.224268, -0.215114, -0.220546, -0.235316, -0.236143, -0.246551, -0.12288},
    {-0.0339072, -0.0124752, -0.00165683, 0.00116012, 0.0313403, 0.0120169, -0.0258488, -0.00685486, -0.0286134},
};

// Window lengths in bars for a timeframe.
struct Spans {
    double perDay = 24;
    int week = 168;              // 7 days
    int day = 24;                // 1 day
    int trend[4] = {96, 168, 336, 720};
    int warm = 720;              // the first bar with every reading
};

Spans spansFor(double barSeconds) {
    Spans s;
    s.perDay = 86400.0 / barSeconds;
    auto bars = [&](double days, int least) { return std::max(least, static_cast<int>(std::lround(days * s.perDay))); };
    s.week = bars(7, 2);
    s.day = bars(1, 2);
    const double days[4] = {4, 7, 14, 30};
    for (int k = 0; k < 4; ++k) s.trend[k] = bars(days[k], 1);
    s.warm = std::max({s.trend[3], s.week - 1, s.day, 4});
    return s;
}

// Every reading at every bar, in O(bars).
struct Prep {
    Spans sp;
    std::vector<double> lc, r, noise, move;  // log close, log move, 7-day noise per bar, day move
    std::vector<Features> f;
    std::vector<uint8_t> ok;
};

double rollStd(const std::vector<double>& s1, const std::vector<double>& s2, size_t i, int n) {
    const double m = (s1[i + 1] - s1[i + 1 - static_cast<size_t>(n)]) / n;
    const double v = (s2[i + 1] - s2[i + 1 - static_cast<size_t>(n)]) / n - m * m;
    return std::sqrt(std::max(v, 1e-18));
}

Prep prepare(const std::vector<Candle>& c, double barSeconds) {
    Prep p;
    const size_t n = c.size();
    if (barSeconds <= 0) barSeconds = compass::guessBarSeconds(c);
    p.sp = spansFor(barSeconds);
    const Spans& sp = p.sp;
    p.lc.resize(n);
    p.r.assign(n, 0);
    p.noise.assign(n, kNaN);
    p.move.assign(n, kNaN);
    p.f.assign(n, {});
    p.ok.assign(n, 0);
    for (size_t i = 0; i < n; ++i) p.lc[i] = std::log(std::max(c[i].c, 1e-300));
    for (size_t i = 1; i < n; ++i) p.r[i] = p.lc[i] - p.lc[i - 1];
    std::vector<double> s1(n + 1, 0), s2(n + 1, 0), sv(n + 1, 0);
    for (size_t i = 0; i < n; ++i) {
        s1[i + 1] = s1[i] + p.r[i];
        s2[i + 1] = s2[i] + p.r[i] * p.r[i];
        sv[i + 1] = sv[i] + c[i].v;
    }
    const auto week = static_cast<size_t>(sp.week);
    for (size_t i = week - 1; i < n; ++i) {
        p.noise[i] = rollStd(s1, s2, i, sp.week);
        p.move[i] = p.noise[i] * std::sqrt(sp.perDay);
    }
    // Highest high and lowest low over the last 7 days, sliding.
    std::deque<size_t> hi, lo;
    std::vector<double> hh(n, kNaN), ll(n, kNaN);
    for (size_t i = 0; i < n; ++i) {
        while (!hi.empty() && c[hi.back()].h <= c[i].h) hi.pop_back();
        hi.push_back(i);
        while (!lo.empty() && c[lo.back()].l >= c[i].l) lo.pop_back();
        lo.push_back(i);
        while (hi.front() + week <= i) hi.pop_front();
        while (lo.front() + week <= i) lo.pop_front();
        if (i + 1 >= week) {
            hh[i] = c[hi.front()].h;
            ll[i] = c[lo.front()].l;
        }
    }
    for (size_t i = static_cast<size_t>(sp.warm); i < n; ++i) {
        const double s = p.noise[i];
        if (!(s > 1e-12)) continue;
        Features& f = p.f[i];
        auto z = [&](int k) { return (p.lc[i] - p.lc[i - static_cast<size_t>(k)]) / (s * std::sqrt(static_cast<double>(k))); };
        double tr = 0;
        for (int k = 0; k < 4; ++k) tr += std::clamp(z(sp.trend[k]), -4.0, 4.0);
        f.trend = tr / 4;
        f.pos7d = (c[i].c - ll[i]) / std::max(hh[i] - ll[i], 1e-12);
        f.z4 = z(4);
        f.zDay = z(sp.day);
        const double meanV = (sv[i + 1] - sv[i + 1 - week]) / sp.week;
        f.volRel = meanV > 0 ? c[i].v / meanV : kNaN;
        f.noiseRatio = rollStd(s1, s2, i, sp.day) / s;
        f.z1 = p.r[i] / s;
        p.ok[i] = 1;
    }
    return p;
}

std::string pct(double v) {
    char b[32];
    std::snprintf(b, sizeof(b), "%s%.1f%%", v >= 0 ? "+" : "-", std::fabs(v));
    return b;
}

// Where a call made at bar i with these levels is answered.
struct Answer {
    size_t end = 0;
    int result = 0;   // +1 target first, -1 stop first, 0 ended unanswered
    bool open = false;
};

Answer race(const std::vector<Candle>& c, size_t i, int side, double target, double stop, size_t maxBars,
            bool lastForming) {
    Answer a;
    const size_t n = c.size();
    for (size_t j = i + 1; j < n; ++j) {
        const bool hitStop = side > 0 ? c[j].l <= stop : c[j].h >= stop;
        const bool hitTarget = side > 0 ? c[j].h >= target : c[j].l <= target;
        if (hitStop || hitTarget) {
            a.end = j;
            a.result = hitStop ? -1 : 1;  // both in one bar: the stop (the bar does not say which came first)
            return a;
        }
        if (j - i >= maxBars && !(lastForming && j + 1 == n)) {
            a.end = j;
            return a;
        }
    }
    a.end = n ? n - 1 : 0;
    a.open = true;
    return a;
}

Record recordOf(const std::vector<const Call*>& calls) {
    Record o;
    double s = 0, s2 = 0, ch = 0;
    for (const Call* k : calls) {
        if (k->open) continue;
        ++o.calls;
        if (k->result > 0) ++o.kept;
        else if (k->result < 0) ++o.broken;
        else ++o.ended;
        s += k->pnlPct;
        s2 += k->pnlPct * k->pnlPct;
        ch += k->chance;
    }
    if (o.calls == 0) return o;
    const double nn = o.calls;
    o.sumPct = s;
    o.avgPct = s / nn;
    o.avgChance = ch / nn;
    const double var = std::max(0.0, s2 / nn - o.avgPct * o.avgPct);
    o.t = var > 0 ? o.avgPct / std::sqrt(var) * std::sqrt(nn) : 0;
    return o;
}

bool sideOn(const Record& r, bool prior, const Settings& s) {
    if (r.calls < s.minCalls) return prior;
    if (r.t >= s.proveT) return true;
    if (r.t <= -s.proveT) return false;
    return prior;
}

}  // namespace

std::string callText(int side, double chance) {
    if (side == 0) return "NEUTRAL";
    char b[32];
    std::snprintf(b, sizeof(b), "%s %.0f%%", side > 0 ? "LONG" : "SHORT", std::floor(chance * 100));
    return b;
}

double targetFor(double barSeconds) { return barSeconds >= 3600 - 1 ? kTargetFar : kTargetNear; }

// The model's chance recalibrated to the stop and target in use: kept = sigmoid(a + b * logit(model)), fitted per
// side on every candidate call (chance 80% or more) of 2020-2023 (8 coins, 1h) for each stop and target; between
// them, interpolated. Checked on 2024-2026: far target, tight stop, SHORT calls given 58-60% came true 57-64%.
double keptChance(int side, double model, double stopMoves, double targetMoves) {
    struct Fit { double stop, a, b; };
    static const Fit kNearLong[] = {{kStopTight, -0.1345, 0.6303}, {kStopMedium, 0.0054, 0.7249}, {kStopWide, 0, 1}};
    static const Fit kNearShort[] = {{kStopTight, 0.3050, 0.3941}, {kStopMedium, 0.0939, 0.7010}, {kStopWide, 0, 1}};
    static const Fit kFarLong[] = {{kStopTight, -0.6657, 0.5315}, {kStopMedium, -0.4991, 0.6122}, {kStopWide, -0.1050, 0.6332}};
    static const Fit kFarShort[] = {{kStopTight, -0.5231, 0.4761}, {kStopMedium, -0.6111, 0.7023}, {kStopWide, -0.4430, 0.8436}};
    if (!std::isfinite(model)) return model;
    const double st = std::clamp(stopMoves, kStopTight, kStopWide);
    const int k = st <= kStopMedium ? 0 : 1;
    auto at = [&](const Fit* f, double* a, double* b) {
        const double w = (st - f[k].stop) / (f[k + 1].stop - f[k].stop);
        *a = f[k].a + w * (f[k + 1].a - f[k].a);
        *b = f[k].b + w * (f[k + 1].b - f[k].b);
    };
    double an, bn, af, bf;
    at(side > 0 ? kNearLong : kNearShort, &an, &bn);
    at(side > 0 ? kFarLong : kFarShort, &af, &bf);
    const double wt = (std::clamp(targetMoves, kTargetNear, kTargetFar) - kTargetNear) / (kTargetFar - kTargetNear);
    const double a = an + wt * (af - an), b = bn + wt * (bf - bn);
    if (a == 0 && b == 1) return model;
    const double m = std::clamp(model, 1e-6, 1 - 1e-6);
    return 1.0 / (1.0 + std::exp(-(a + b * std::log(m / (1 - m)))));
}

std::string stopName(double stopMoves) {
    if (stopMoves <= 0.8) return "tight";
    if (stopMoves <= 1.2) return "medium";
    return "wide";
}

double chanceOf(int side, const Features& f) {
    const double x[7] = {f.trend, f.pos7d, f.z4, f.zDay, f.volRel, f.noiseRatio, f.z1};
    const auto& w = side > 0 ? kLong : kShort;
    double logit = side > 0 ? kLongBias : kShortBias;
    for (int k = 0; k < 7; ++k) {
        const int bin = std::isfinite(x[k]) ? static_cast<int>(std::lower_bound(kCuts[k], kCuts[k] + 9, x[k]) - kCuts[k]) : 4;
        if (bin > 0) logit += w[k][bin - 1];
    }
    return 1.0 / (1.0 + std::exp(-logit));
}

std::vector<double> dayMoves(const std::vector<Candle>& c, double barSeconds) {
    Prep p = prepare(c, barSeconds);
    return p.move;
}

bool features(const std::vector<Candle>& c, size_t i, double barSeconds, Features* out) {
    if (i >= c.size()) return false;
    Prep p = prepare(c, barSeconds);
    if (!p.ok[i]) return false;
    *out = p.f[i];
    return true;
}

Output compute(const std::vector<Candle>& c, double barSeconds, const Settings& s, bool lastForming) {
    Output o;
    o.longOn = s.longPrior;
    o.shortOn = s.shortPrior;
    const size_t n = c.size();
    if (barSeconds <= 0) barSeconds = compass::guessBarSeconds(c);
    const double target = s.targetMoves > 0 ? s.targetMoves : targetFor(barSeconds);
    o.targetMoves = target;
    Prep p = prepare(c, barSeconds);
    o.warmBars = static_cast<size_t>(p.sp.warm);
    o.move.assign(n, kNaNf);
    o.chanceLong.assign(n, kNaNf);
    o.chanceShort.assign(n, kNaNf);
    for (size_t i = 0; i < n; ++i)
        if (std::isfinite(p.move[i])) o.move[i] = static_cast<float>(p.move[i]);
    const size_t maxBars = static_cast<size_t>(std::max(1L, std::lround(s.maxDays * p.sp.perDay)));
    const size_t pauseBars = s.pauseHours > 0 ? static_cast<size_t>(std::max(1L, std::lround(s.pauseHours * p.sp.perDay / 24))) : 0;
    o.callLong = keptChance(1, s.callLong, s.stopMoves, target);
    o.callShort = keptChance(-1, s.callShort, s.stopMoves, target);
    const size_t lastClosed = lastForming ? (n >= 2 ? n - 2 : 0) : (n ? n - 1 : 0);
    auto levels = [&](size_t i, int side, double* tg, double* stop) {
        *tg = c[i].c * std::exp(side * target * p.move[i]);
        *stop = c[i].c * std::exp(-side * s.stopMoves * p.move[i]);
    };

    // The same race entered at every bar: how often the target came first.
    int keptL = 0, keptS = 0;
    for (size_t i = o.warmBars; n && i <= lastClosed; ++i) {
        if (!p.ok[i]) continue;
        for (int side : {1, -1}) {
            double tg, st;
            levels(i, side, &tg, &st);
            Answer a = race(c, i, side, tg, st, maxBars, lastForming);
            if (a.open || a.result == 0) continue;
            if (side > 0) {
                ++o.racesLong;
                keptL += a.result > 0;
            } else {
                ++o.racesShort;
                keptS += a.result > 0;
            }
        }
    }
    if (o.racesLong >= 20) o.chanceAllLong = static_cast<double>(keptL) / o.racesLong;
    if (o.racesShort >= 20) o.chanceAllShort = static_cast<double>(keptS) / o.racesShort;

    // Candidate calls of each side, one at a time per side; the chart shows one at a time.
    // A side's next candidate starts only once its last one is answered, so its paper record
    // at that bar is every candidate before it.
    struct Running {
        int calls = 0;
        double s = 0, s2 = 0;
        bool on(bool prior, const Settings& st) const {
            if (calls < st.minCalls) return prior;
            const double m = s / calls, var = std::max(0.0, s2 / calls - m * m);
            const double t = var > 0 ? m / std::sqrt(var) * std::sqrt(static_cast<double>(calls)) : 0;
            return t >= st.proveT ? true : t <= -st.proveT ? false : prior;
        }
    } run[2];
    size_t freeAt[2] = {0, 0};   // a side's next candidate may start at this bar
    size_t shownFree = 0;        // the next shown call may start at this bar
    for (size_t i = o.warmBars; n && i < n; ++i) {
        if (!p.ok[i]) continue;
        const double pl = chanceOf(1, p.f[i]), ps = chanceOf(-1, p.f[i]);
        o.chanceLong[i] = static_cast<float>(keptChance(1, pl, s.stopMoves, target));
        o.chanceShort[i] = static_cast<float>(keptChance(-1, ps, s.stopMoves, target));
        if (i > lastClosed) continue;
        int bestShown = -1;
        double bestMargin = -1;
        size_t made[2] = {SIZE_MAX, SIZE_MAX};
        for (int k = 0; k < 2; ++k) {
            const int side = k == 0 ? 1 : -1;
            const double ch = k == 0 ? pl : ps;
            const double bar = k == 0 ? s.callLong : s.callShort;
            if (ch < bar || i < freeAt[k]) continue;
            const bool on = run[k].on(k == 0 ? s.longPrior : s.shortPrior, s);
            Call call;
            call.side = side;
            call.start = i;
            call.entry = c[i].c;
            call.model = ch;
            call.chance = keptChance(side, ch, s.stopMoves, target);
            levels(i, side, &call.target, &call.stop);
            Answer a = race(c, i, side, call.target, call.stop, maxBars, lastForming);
            call.end = a.end;
            call.result = a.result;
            call.open = a.open;
            call.exit = a.result > 0 ? call.target : a.result < 0 ? call.stop : c[a.end].c;
            const double hours = static_cast<double>(a.end - i) * barSeconds / 3600.0;
            const double funding = side * s.fundingPct8h * hours / 8.0;
            const double move = side * (call.exit / call.entry - 1) * 100;
            call.pnlPct = a.result > 0   ? move - s.takerPct - s.makerPct - funding
                          : a.result < 0 ? move - 2 * s.takerPct - s.slipPct - funding
                                         : move - 2 * s.takerPct - funding;
            freeAt[k] = a.open ? SIZE_MAX : a.end;
            if (!a.open) {
                ++run[k].calls;
                run[k].s += call.pnlPct;
                run[k].s2 += call.pnlPct * call.pnlPct;
            }
            made[k] = o.calls.size();
            o.calls.push_back(call);
            if (on && i >= shownFree && ch - bar > bestMargin) {
                bestMargin = ch - bar;
                bestShown = k;
            }
        }
        if (bestShown >= 0) {
            Call& k = o.calls[made[bestShown]];
            k.shown = true;
            shownFree = k.open ? SIZE_MAX : k.end;
            // After a call that lost, it rests on this market: broken calls come in runs.
            if (!k.open && k.pnlPct < 0 && pauseBars) shownFree = k.end + pauseBars;
        }
    }

    std::vector<const Call*> shown, sides[2];
    for (const auto& k : o.calls) {
        if (k.shown) shown.push_back(&k);
        sides[k.side > 0 ? 0 : 1].push_back(&k);
    }
    o.record = recordOf(shown);
    o.longs = recordOf(sides[0]);
    o.shorts = recordOf(sides[1]);
    o.longOn = sideOn(o.longs, s.longPrior, s);
    o.shortOn = sideOn(o.shorts, s.shortPrior, s);
    for (size_t j = 0; j < o.calls.size(); ++j)
        if (o.calls[j].shown && o.calls[j].open) {
            o.now = o.calls[j].side;
            o.nowCall = static_cast<int>(j);
        }

    if (o.now != 0) {
        const Call& k = o.calls[static_cast<size_t>(o.nowCall)];
        const double so = static_cast<double>(n - 1 - k.start) * barSeconds;
        o.verdict = callText(k.side, k.chance);
        o.reason = "Waiting for the target: " + (so > 0 ? compass::durationText(so) + " so far, " : std::string()) +
                   pct(k.pnlPct) + " now.";
        return o;
    }
    o.verdict = "NEUTRAL";
    const size_t last = lastClosed;
    // Resting after a call that lost: when it may call again.
    const Call* lastShown = nullptr;
    for (size_t j = o.calls.size(); j-- > 0;)
        if (o.calls[j].shown) {
            lastShown = &o.calls[j];
            break;
        }
    if (pauseBars && lastShown && !lastShown->open && lastShown->pnlPct < 0 && n > 0 && lastShown->end + pauseBars > last + 1) {
        const size_t free = lastShown->end + pauseBars;
        const double bs = barSeconds;
        o.restUntil = c[lastShown->end].t + static_cast<double>(pauseBars) * bs;
        const double left = static_cast<double>(free - last) * bs;  // until the close of the first bar that may call
        o.reason = "Resting after a call that lost: no new call here for " + compass::durationText(std::max(left, bs)) +
                   " more (it rests " + compass::durationText(static_cast<double>(pauseBars) * bs) +
                   " after each loss, since broken calls come in runs).";
        return o;
    }
    if (n == 0 || last < o.warmBars || !p.ok[last]) {
        o.reason = "Warming up: it reads 30 days, so it needs " + std::to_string(o.warmBars + 1) + " bars.";
        return o;
    }
    const double pl = o.chanceLong[last], ps = o.chanceShort[last];
    char b[200];
    if (pl >= o.callLong && !o.longOn)
        std::snprintf(b, sizeof(b), "LONG %.0f%% now, but LONG calls have not made money here, so they stay off.",
                      std::floor(pl * 100));
    else if (ps >= o.callShort && !o.shortOn)
        std::snprintf(b, sizeof(b), "SHORT %.0f%% now, but SHORT calls have lost money here, so they stay off.",
                      std::floor(ps * 100));
    else if (pl >= o.callLong || ps >= o.callShort)
        std::snprintf(b, sizeof(b), "A call is likely enough, but the one before it is still open on paper.");
    else
        std::snprintf(b, sizeof(b), "Not likely enough: LONG %.0f%%, SHORT %.0f%%. A call needs %.0f%% or %.0f%%.",
                      std::floor(pl * 100), std::floor(ps * 100), std::floor(o.callLong * 100), std::floor(o.callShort * 100));
    o.reason = b;
    return o;
}

std::vector<double> callSeries(const Output& o) {
    std::vector<double> v(o.move.size(), 0.0);
    for (const auto& k : o.calls)
        if (k.shown && k.start < v.size()) v[k.start] = k.side;
    return v;
}

}  // namespace cw::odds
