#include "indicators/pulse.hpp"

#include <algorithm>
#include <cmath>

#include "core/util.hpp"
#include "indicators/indicators.hpp"

namespace cw::pulse {

namespace {

constexpr double kParkinson = 0.36067376022224085;  // 1 / (4 ln 2)
constexpr size_t kEffortWindow = 100;
constexpr size_t kEffortMinimum = 10;

double rangeTerm(const Candle& k) {
    if (!(k.h > 0) || !(k.l > 0) || k.h < k.l) return 0;
    double r = std::log(k.h / k.l);
    return std::isfinite(r) ? r * r * kParkinson : 0;
}

double gapTerm(const std::vector<Candle>& c, size_t i) {
    if (i == 0 || !(c[i].o > 0) || !(c[i - 1].c > 0)) return 0;
    double g = std::log(c[i].o / c[i - 1].c);
    return std::isfinite(g) ? g * g : 0;
}

// Volume per movement against the median of the previous candles' (1 = usual).
double effortOf(const std::vector<double>& previous, double raw) {
    if (previous.size() < kEffortMinimum || !(raw > 0)) return 1;
    size_t from = previous.size() > kEffortWindow ? previous.size() - kEffortWindow : 0;
    std::vector<double> w(previous.begin() + static_cast<std::ptrdiff_t>(from), previous.end());
    w.erase(std::remove_if(w.begin(), w.end(), [](double x) { return !(x > 0); }), w.end());
    if (w.size() < kEffortMinimum) return 1;
    auto mid = w.begin() + static_cast<std::ptrdiff_t>(w.size() / 2);
    std::nth_element(w.begin(), mid, w.end());
    return *mid > 0 ? raw / *mid : 1;
}

struct Moments {
    double sizeVar = 0, extreme = 0, kurt = 0;
};

Moments momentsOf(const std::vector<Candle>& b) {
    Moments m;
    std::vector<double> r, rng;
    for (size_t j = 0; j < b.size(); ++j) {
        if (b[j].h > 0 && b[j].l > 0) rng.push_back(std::log(b[j].h / b[j].l));
        if (j > 0 && b[j].c > 0 && b[j - 1].c > 0) r.push_back(std::log(b[j].c / b[j - 1].c));
    }
    if (r.size() < 10 || rng.size() < 10) return m;
    double n = static_cast<double>(r.size()), mean = 0, v = 0, m4 = 0;
    for (double x : r) mean += x;
    mean /= n;
    for (double x : r) {
        double d = x - mean;
        v += d * d;
        m4 += d * d * d * d;
    }
    v /= n;
    m4 /= n;
    if (v > 0) {
        m.kurt = m4 / (v * v) - 3;
        double sd = std::sqrt(v);
        int far = 0;
        for (double x : r) far += std::fabs(x - mean) > 3 * sd;
        m.extreme = far / n;
    }
    double rm = 0, rv = 0;
    for (double x : rng) rm += x;
    rm /= static_cast<double>(rng.size());
    for (double x : rng) rv += (x - rm) * (x - rm);
    rv /= static_cast<double>(rng.size());
    m.sizeVar = rm > 0 ? std::sqrt(rv) / rm : 0;
    return m;
}

}  // namespace

double movement(const std::vector<Candle>& c, size_t i) {
    if (i >= c.size()) return 0;
    return rangeTerm(c[i]) + gapTerm(c, i);
}

double averageMovement(const std::vector<Candle>& c) {
    if (c.empty()) return 0;
    double sum = 0;
    for (size_t i = 0; i < c.size(); ++i) sum += movement(c, i);
    return sum / static_cast<double>(c.size());
}

double unitFor(const std::vector<Candle>& c, double size) {
    double a = averageMovement(c);
    return a > 0 && size > 0 ? size * a : 0;
}

double unitPct(double unit) { return unit > 0 ? 100.0 * std::sqrt(unit) : 0; }

std::vector<Candle> build(const std::vector<Candle>& c, double unit, std::vector<size_t>* completedAt, bool includeForming,
                          std::vector<Info>* info, size_t maxCandles) {
    std::vector<Candle> out;
    if (completedAt) completedAt->clear();
    if (info) info->clear();
    if (c.empty() || !(unit > 0)) return out;
    Candle cur;
    bool open = false;
    double acc = 0;     // movement that counts toward the unit (with the gap before the first candle)
    double inside = 0;  // movement from the candle's open to its close
    size_t first = 0;
    std::vector<double> raws;  // volume per movement of the finished candles
    auto describe = [&](size_t last) {
        Info in;
        in.first = first;
        in.last = last;
        in.move = acc / unit;
        if (inside > 0 && cur.o > 0 && cur.c > 0) in.z = std::log(cur.c / cur.o) / std::sqrt(inside);
        double raw = acc > 0 ? ind::candleVolume(cur) / acc : 0;
        in.effort = effortOf(raws, raw);
        return std::pair{in, raw};
    };
    for (size_t i = 0; i < c.size() && out.size() < maxCandles; ++i) {
        const Candle& k = c[i];
        double range = rangeTerm(k), gap = gapTerm(c, i);
        if (!open) {
            cur = k;
            open = true;
            first = i;
            acc = range + gap;
            inside = range;
        } else {
            cur.h = std::max(cur.h, k.h);
            cur.l = std::min(cur.l, k.l);
            cur.c = k.c;
            cur.v += k.v;
            cur.turnover += k.turnover;
            acc += range + gap;
            inside += range + gap;
        }
        if (acc >= unit) {
            out.push_back(cur);
            if (completedAt) completedAt->push_back(i);
            if (info) {
                auto [in, raw] = describe(i);
                info->push_back(in);
                raws.push_back(raw);
            }
            open = false;
        }
    }
    if (open && includeForming && out.size() < maxCandles) {
        out.push_back(cur);
        if (completedAt) completedAt->push_back(c.size() - 1);
        if (info) info->push_back(describe(c.size() - 1).first);
    }
    return out;
}

Character character(const std::vector<Candle>& p, size_t closed) {
    Character ch;
    closed = std::min(closed, p.size());
    int same = 0, n = 0;
    for (size_t j = 2; j < closed; ++j) {
        double a = p[j - 1].c - p[j - 2].c, b = p[j].c - p[j - 1].c;
        if (a == 0 || b == 0) continue;
        ++n;
        same += (a > 0) == (b > 0);
    }
    ch.n = n;
    if (n == 0) return ch;
    ch.rate = static_cast<double>(same) / n;
    ch.t = (ch.rate - 0.5) / std::sqrt(0.25 / n);
    if (n >= 50 && std::fabs(ch.t) >= 2) ch.tendency = ch.t > 0 ? 1 : -1;
    return ch;
}

Quality quality(const std::vector<Candle>& real, double unit) {
    Quality q;
    auto p = build(real, unit);
    if (p.size() < 30) return q;
    q.pulses = static_cast<int>(p.size());
    q.clockPer = std::max(1, static_cast<int>(std::lround(static_cast<double>(real.size()) / static_cast<double>(p.size()))));
    std::vector<Candle> clock;
    const size_t per = static_cast<size_t>(q.clockPer);
    for (size_t i = 0; i + per <= real.size(); i += per) {
        Candle k = real[i];
        for (size_t j = i + 1; j < i + per; ++j) {
            k.h = std::max(k.h, real[j].h);
            k.l = std::min(k.l, real[j].l);
            k.c = real[j].c;
            k.v += real[j].v;
            k.turnover += real[j].turnover;
        }
        clock.push_back(k);
    }
    Moments mp = momentsOf(p), mc = momentsOf(clock);
    q.sizeVarPulse = mp.sizeVar;
    q.sizeVarClock = mc.sizeVar;
    q.extremePulse = mp.extreme;
    q.extremeClock = mc.extreme;
    q.kurtPulse = mp.kurt;
    q.kurtClock = mc.kurt;
    return q;
}

std::string characterText(const Character& ch) {
    if (ch.n < 50) return "Too few pulse candles yet to tell whether moves here continue or reverse.";
    std::string share = fmt(ch.rate * 100, 0) + "% of " + std::to_string(ch.n);
    if (ch.tendency > 0) return "Moves here tend to continue: " + share + " pulse candles went the same way as the one before.";
    if (ch.tendency < 0)
        return "Moves here tend to reverse: only " + share + " pulse candles went the same way as the one before.";
    return "No clear tendency: " + share + " pulse candles went the same way as the one before, close to a coin flip.";
}

std::string qualityText(const Quality& q) {
    if (q.pulses < 30 || !(q.sizeVarPulse > 0) || !(q.sizeVarClock > 0)) return "";
    double even = q.sizeVarClock / q.sizeVarPulse;
    std::string s = q.clockPer > 1 ? "Against ordinary candles grouped " + std::to_string(q.clockPer) + " at a time: "
                                   : "Against ordinary candles: ";
    s += even >= 1.1 ? "sizes " + fmt(even, 1) + "x more even" : "sizes about as even";
    // Extreme: a move beyond 3 standard deviations (a bell curve has 0.3% of them).
    if (q.extremeClock > 0 || q.extremePulse > 0)
        s += ", extreme moves in " + fmt(q.extremePulse * 100, 1) + "% of candles instead of " + fmt(q.extremeClock * 100, 1) + "%.";
    else
        s += ", and no extreme moves in either.";
    return s;
}

std::string convictionText(double z) {
    double a = std::fabs(z);
    if (a >= 2) return "moved one way";
    if (a >= 1) return "mostly one way";
    return "back and forth";
}

std::string effortText(double effort) {
    if (effort >= 1.5) return "heavy";
    if (effort <= 0.67) return "light";
    return "usual";
}

std::string durationText(double seconds) {
    if (!(seconds > 0)) return "";
    long m = std::max(1L, std::lround(seconds / 60));
    if (m < 60) return std::to_string(m) + "m";
    long h = m / 60;
    m %= 60;
    if (h < 48) return std::to_string(h) + "h" + (m ? " " + std::to_string(m) + "m" : "");
    long d = h / 24;
    h %= 24;
    return std::to_string(d) + "d" + (h ? " " + std::to_string(h) + "h" : "");
}

}  // namespace cw::pulse
