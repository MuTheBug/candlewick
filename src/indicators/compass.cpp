#include "indicators/compass.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>

namespace cw::compass {

namespace {

constexpr float kNaNf = std::numeric_limits<float>::quiet_NaN();

std::string pct(double v) {
    char b[32];
    std::snprintf(b, sizeof(b), "%s%.1f%%", v >= 0 ? "+" : "-", std::fabs(v));
    return b;
}

// Finished results -> a record.
Record recordOf(const std::vector<double>& r) {
    Record o;
    o.calls = static_cast<int>(r.size());
    if (r.empty()) return o;
    double s = 0, s2 = 0;
    for (double x : r) {
        s += x;
        s2 += x * x;
        if (x > 0) ++o.wins;
    }
    const double n = static_cast<double>(r.size());
    o.sumPct = s;
    o.avgPct = s / n;
    const double var = std::max(0.0, s2 / n - o.avgPct * o.avgPct);
    o.t = var > 0 ? o.avgPct / std::sqrt(var) * std::sqrt(n) : 0;
    return o;
}

}  // namespace

const char* callWord(int side) { return side > 0 ? "LONG" : side < 0 ? "SHORT" : "NEUTRAL"; }

std::string durationText(double seconds) {
    char b[48];
    const double m = seconds / 60, h = seconds / 3600, d = seconds / 86400;
    if (d >= 2) std::snprintf(b, sizeof(b), "%.0f days", d);
    else if (h >= 2) std::snprintf(b, sizeof(b), "%.0f hours", h);
    else if (h >= 1) std::snprintf(b, sizeof(b), "1 hour");
    else std::snprintf(b, sizeof(b), "%.0f minutes", std::max(1.0, m));
    return b;
}

double guessBarSeconds(const std::vector<Candle>& c) {
    if (c.size() < 3) return 3600;
    std::vector<double> gaps;
    for (size_t i = c.size() > 400 ? c.size() - 400 : 1; i < c.size(); ++i)
        if (c[i].t > c[i - 1].t) gaps.push_back(c[i].t - c[i - 1].t);
    if (gaps.empty()) return 3600;
    std::nth_element(gaps.begin(), gaps.begin() + static_cast<long>(gaps.size() / 2), gaps.end());
    return gaps[gaps.size() / 2];
}

Output compute(const std::vector<Candle>& c, double barSeconds, const Settings& s, bool lastForming) {
    Output o;
    const size_t n = c.size();
    if (barSeconds <= 0) barSeconds = guessBarSeconds(c);
    const double perDay = 86400.0 / barSeconds;
    for (size_t k = 0; k < 4; ++k)
        o.spanBars[k] = barSeconds >= 1.5 * 86400 ? static_cast<int>(std::lround(s.spanDays[k]))
                                                  : std::max(2, static_cast<int>(std::lround(s.spanDays[k] * perDay)));
    const int longest = *std::max_element(o.spanBars.begin(), o.spanBars.end());
    o.warmBars = static_cast<size_t>(longest) + 200;
    o.reading.assign(n, kNaNf);
    o.call.assign(n, 0);
    if (n < 2) {
        o.verdict = "NEUTRAL";
        o.reason = "Not enough bars yet.";
        return o;
    }

    // Volatility at each bar's close: EWMA of squared log returns, this bar included.
    const int halfLife = barSeconds >= 86400 ? 30 : 60;
    const double lam = std::pow(0.5, 1.0 / halfLife);
    std::vector<double> lc(n), sig(n);
    for (size_t i = 0; i < n; ++i) lc[i] = std::log(std::max(c[i].c, 1e-12));
    double acc = n > 1 ? (lc[1] - lc[0]) * (lc[1] - lc[0]) : 0;
    for (size_t i = 0; i < n; ++i) {
        double r = i > 0 ? lc[i] - lc[i - 1] : 0;
        acc = lam * acc + (1 - lam) * r * r;
        sig[i] = std::sqrt(acc);
    }
    for (size_t i = o.warmBars; i < n; ++i) {
        if (!(sig[i] > 0)) continue;
        double sum = 0;
        for (int L : o.spanBars) {
            double z = (lc[i] - lc[i - static_cast<size_t>(L)]) / (sig[i] * std::sqrt(static_cast<double>(L)));
            sum += std::clamp(z, -4.0, 4.0);
        }
        o.reading[i] = static_cast<float>(sum / 4);
    }

    // Candidate calls of each side, and the gate: a side keeps its default until it has
    // minCalls finished paper calls, then it is on at evidence >= proveT, off at <= -proveT.
    const size_t last = lastForming && n > 1 ? n - 2 : n - 1;  // last bar a call may start or end on
    const double fundPerBar = s.fundingPct8h * barSeconds / (8 * 3600.0);
    auto result = [&](int side, size_t a, size_t b) {
        double move = (c[b].c / c[a].c - 1) * 100;
        return side * move - 2 * s.feePct - side * fundPerBar * static_cast<double>(b - a);
    };
    for (int side : {1, -1}) {
        const bool prior = side > 0 ? s.longPrior : s.shortPrior;
        std::vector<std::pair<size_t, double>> done;  // (end bar, result) of finished paper calls
        bool on = prior;
        size_t i = o.warmBars;
        while (i <= last) {
            float v = o.reading[i];
            if (!(std::isfinite(v) && side * v > s.enterAt)) {
                ++i;
                continue;
            }
            // Its side's record from the calls that had finished by now.
            std::vector<double> past;
            for (const auto& [e, r] : done)
                if (e <= i) past.push_back(r);
            on = prior;
            if (static_cast<int>(past.size()) >= s.minCalls) {
                double t = recordOf(past).t;
                if (t >= s.proveT) on = true;
                else if (t <= -s.proveT) on = false;
            }
            size_t j = i + 1;
            while (j <= last && !(std::isfinite(o.reading[j]) && side * o.reading[j] < s.exitAt)) ++j;
            Call k;
            k.side = side;
            k.start = i;
            k.shown = on;
            k.entry = c[i].c;
            if (j <= last) {
                k.end = j;
                k.exit = c[j].c;
                k.pnlPct = result(side, i, j);
                done.push_back({j, k.pnlPct});
            } else {
                k.open = true;
                k.end = n - 1;
                k.exit = c[n - 1].c;
                k.pnlPct = result(side, i, n - 1);
            }
            o.calls.push_back(k);
            i = j;
        }
        // What the next call of this side would do, from everything finished.
        std::vector<double> all;
        for (const auto& d : done) all.push_back(d.second);
        bool next = prior;
        if (static_cast<int>(all.size()) >= s.minCalls) {
            double t = recordOf(all).t;
            if (t >= s.proveT) next = true;
            else if (t <= -s.proveT) next = false;
        }
        (side > 0 ? o.longOn : o.shortOn) = next;
        (side > 0 ? o.longs : o.shorts) = recordOf(all);
    }
    std::sort(o.calls.begin(), o.calls.end(), [](const Call& a, const Call& b) { return a.start < b.start; });

    // The chart's calls: per bar, the record and the call now.
    std::vector<double> shown;
    for (const Call& k : o.calls) {
        if (!k.shown) continue;
        size_t to = k.open ? n : k.end;
        for (size_t i = k.start; i < to; ++i) o.call[i] = static_cast<int8_t>(k.side);
        if (!k.open) shown.push_back(k.pnlPct);
        else {
            o.now = k.side;
            o.nowPct = k.pnlPct;
            o.nowBars = n - 1 - k.start;
        }
    }
    o.record = recordOf(shown);

    // Following the calls against holding: what 100 became (compounded, costs included).
    if (n > o.warmBars + 1) {
        double f = 1, h = 1, fHi = 1, hHi = 1;
        for (size_t i = o.warmBars + 1; i < n; ++i) {
            double r = (c[i].c / c[i - 1].c - 1) * 100;
            int p = o.call[i - 1], q = i >= 2 ? o.call[i - 2] : 0;
            f *= std::max(0.0, 1 + (p * r - p * fundPerBar - s.feePct * std::abs(p - q)) / 100);
            h *= std::max(0.0, 1 + (r - fundPerBar) / 100);
            fHi = std::max(fHi, f);
            hHi = std::max(hHi, h);
            if (fHi > 0) o.followDrop = std::min(o.followDrop, (f / fHi - 1) * 100);
            if (hHi > 0) o.holdDrop = std::min(o.holdDrop, (h / hHi - 1) * 100);
        }
        o.followPct = (f - 1) * 100;
        o.holdPct = (h - 1) * 100;
    }

    // In words.
    const float now = n > 0 ? o.reading[last] : kNaNf;
    if (o.now != 0) {
        o.verdict = std::string(callWord(o.now)) + " for " + durationText(static_cast<double>(o.nowBars) * barSeconds) + ", " +
                    pct(o.nowPct) + " so far";
    } else {
        o.verdict = "NEUTRAL";
        if (!std::isfinite(now))
            o.reason = "Warming up: it reads the trend over 4 to 30 days, so it needs " +
                       std::to_string(o.warmBars) + " bars.";
        else if (now > s.enterAt && !o.longOn)
            o.reason = "The trend is up, but LONG calls have lost money here.";
        else if (now < -s.enterAt && !o.shortOn)
            o.reason = o.shorts.calls >= s.minCalls ? "The trend is down, but SHORT calls have not made money here."
                                                    : "The trend is down. SHORT calls stay off until they make money here.";
        else
            o.reason = "No clear trend over 4 to 30 days.";
    }
    return o;
}

std::vector<double> callSeries(const Output& o) {
    std::vector<double> v(o.call.size());
    for (size_t i = 0; i < v.size(); ++i) v[i] = o.call[i];
    return v;
}

Luck luckBaseline(const std::vector<Candle>& c, double barSeconds, const Settings& s, int runs, unsigned seed) {
    Luck out;
    if (c.size() < 300 || runs <= 0) return out;
    if (barSeconds <= 0) barSeconds = guessBarSeconds(c);
    double sum = 0, follow = 0;
    for (int k = 0; k < runs; ++k) {
        // The same close-to-close moves in a random order, on the same times.
        std::vector<double> r(c.size() - 1);
        for (size_t i = 1; i < c.size(); ++i) r[i - 1] = c[i].c / c[i - 1].c;
        std::mt19937 rng(seed + static_cast<unsigned>(k) * 7919u);
        std::shuffle(r.begin(), r.end(), rng);
        std::vector<Candle> fake(c.size());
        double px = c.front().c;
        for (size_t i = 0; i < c.size(); ++i) {
            if (i > 0) px *= r[i - 1];
            Candle& d = fake[i];
            d.t = c[i].t;
            d.o = d.h = d.l = d.c = px;
            d.v = c[i].v;
        }
        Output o = compute(fake, barSeconds, s);
        for (const Call& q : o.calls)
            if (q.shown && !q.open) {
                ++out.calls;
                if (q.pnlPct > 0) ++out.wins;
                sum += q.pnlPct;
            }
        follow += o.followPct;
        ++out.runs;
    }
    out.avgPct = out.calls ? sum / out.calls : 0;
    out.followPct = follow / out.runs;
    return out;
}

}  // namespace cw::compass
