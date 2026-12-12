#include "indicators/gainers.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

#include "core/util.hpp"
#include "indicators/gainers_model.hpp"

namespace cw::gainers {

namespace {

namespace M = model;
constexpr double kEps = 1e-9;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

int binOf(int j, double v) {
    int b = 0;
    for (int e = 0; e < M::kBins - 1; ++e)
        if (M::kEdges[j][e] <= v) ++b;
    return b;
}

double logOdds(const double* w, const double* x) {
    double s = w[0];
    for (int j = 0; j < M::kFeatures; ++j) s += w[1 + j * M::kBins + binOf(j, x[j])];
    return s;
}

double sigmoid(double z) { return 1.0 / (1.0 + std::exp(-z)); }

// What input j adds to the log-odds against the average of its bins (both models).
double lift(int j, double v) {
    const int b = binOf(j, v);
    double mu = 0, md = 0;
    for (int k = 0; k < M::kBins; ++k) {
        mu += M::kUp[1 + j * M::kBins + k];
        md += M::kDown[1 + j * M::kBins + k];
    }
    mu /= M::kBins;
    md /= M::kBins;
    return 0.5 * ((M::kUp[1 + j * M::kBins + b] - mu) + (M::kDown[1 + j * M::kBins + b] - md));
}

std::string times(double x) { return fmt(x, x < 10 ? 1 : 0) + "x"; }

// Prefix sums over the hours, so a window's sum is one subtraction.
struct Sums {
    std::vector<double> r, r2, q;  // sums of r[0..i-1], r^2 and quote volume
    explicit Sums(const std::vector<Candle>& h) : r(h.size() + 1, 0), r2(h.size() + 1, 0), q(h.size() + 1, 0) {
        for (size_t i = 0; i < h.size(); ++i) {
            const double ret = i == 0 || !(h[i].c > 0) || !(h[i - 1].c > 0) ? 0.0 : std::log(h[i].c / h[i - 1].c);
            r[i + 1] = r[i] + ret;
            r2[i + 1] = r2[i] + ret * ret;
            const double qv = h[i].turnover > 0 ? h[i].turnover : h[i].v * h[i].c;
            q[i + 1] = q[i] + (std::isfinite(qv) ? qv : 0.0);
        }
    }
    // Over the w hours ending at R.
    double sum(const std::vector<double>& s, int R, int w) const { return s[static_cast<size_t>(R + 1)] - s[static_cast<size_t>(R + 1 - w)]; }
    double sd(int R, int w) const {
        const double m = sum(r, R, w) / w, m2 = sum(r2, R, w) / w;
        return std::sqrt(std::max(m2 - m * m, 1e-12));
    }
};

bool inputsAt(const std::vector<Candle>& h, const Sums& S, int R, double* x, double* sd168Out, double* q24Out) {
    if (R < kNeedHours - 1 || R >= static_cast<int>(h.size())) return false;
    auto L = [&](int i) { return std::log(h[static_cast<size_t>(i)].c); };
    const double s24 = S.sd(R, 24), s168 = S.sd(R, 168), s720 = S.sd(R, 720);
    double hi168 = -1e300, lo168 = 1e300, hi720 = -1e300, lo720 = 1e300;
    for (int i = R - 719; i <= R; ++i) {
        const double lh = std::log(h[static_cast<size_t>(i)].h), ll = std::log(h[static_cast<size_t>(i)].l);
        hi720 = std::max(hi720, lh);
        lo720 = std::min(lo720, ll);
        if (i > R - 168) {
            hi168 = std::max(hi168, lh);
            lo168 = std::min(lo168, ll);
        }
    }
    const double q1 = S.sum(S.q, R, 1), q4 = S.sum(S.q, R, 4), q24 = S.sum(S.q, R, 24), q168 = S.sum(S.q, R, 168),
                 q720 = S.sum(S.q, R, 720);
    const double LR = L(R);
    x[0] = (LR - L(R - 1)) / s168;
    x[1] = (LR - L(R - 4)) / (s168 * 2);
    x[2] = (LR - L(R - 24)) / (s168 * std::sqrt(24.0));
    x[3] = (LR - L(R - 72)) / (s168 * std::sqrt(72.0));
    x[4] = (LR - L(R - 168)) / (s720 * std::sqrt(168.0));
    x[5] = std::log((q1 + kEps) / (q168 / 168 + kEps));
    x[6] = std::log((q4 + kEps) / (q168 / 42 + kEps));
    x[7] = std::log((q24 + kEps) / (q720 / 30 + kEps));
    x[8] = std::log((q168 + kEps) / (q720 / 30 * 7 + kEps));
    x[9] = std::log(s24 / s168);
    x[10] = std::log(s168 / s720);
    x[11] = (LR - lo168) / (hi168 - lo168 + kEps);
    x[12] = (LR - hi720) / (s720 * std::sqrt(24.0));
    x[13] = (LR - lo720) / (s720 * std::sqrt(24.0));
    x[14] = std::log(s168);
    x[15] = std::log(q24 + 1);
    for (int j = 0; j < M::kFeatures; ++j)
        if (!std::isfinite(x[j])) return false;
    if (sd168Out) *sd168Out = s168;
    if (q24Out) *q24Out = q24;
    return true;
}

void describe(Reading& r) {
    const double* x = r.inputs;
    struct G {
        const char* name;
        std::vector<int> idx;
    };
    static const G groups[] = {{"volume", {5, 6, 7, 8, 15}}, {"swings", {9, 10, 14}}, {"run", {0, 1, 2, 3, 4}}, {"range", {11, 12, 13}}};
    for (const auto& g : groups) {
        Part p;
        p.name = g.name;
        for (int j : g.idx) p.weight += lift(j, x[j]);
        if (p.name == "volume") p.text = "volume " + times(std::exp(x[7])) + " its 30-day normal (last hour " + times(std::exp(x[5])) + ")";
        else if (p.name == "swings")
            p.text = "swings " + fmt(std::exp(x[14]) * 100.0, 2) + "% an hour, " + times(std::exp(x[10])) + " the month's";
        else if (p.name == "run")
            p.text = std::string(x[3] >= 0 ? "up " : "down ") + fmt(std::fabs(x[3]), 1) + " swings over 3 days, " + (x[4] >= 0 ? "up " : "down ") +
                     fmt(std::fabs(x[4]), 1) + " over 7";
        else
            p.text = x[12] > -0.5 ? "at its 30-day high" : x[13] < 0.5 ? "at its 30-day low"
                                                                         : fmt(x[11] * 100.0, 0) + "% up its 7-day range";
        r.parts.push_back(p);
    }
    std::stable_sort(r.parts.begin(), r.parts.end(), [](const Part& a, const Part& b) { return a.weight > b.weight; });
    std::string text;
    for (const auto& p : r.parts)
        if (p.weight > 0.1) text += (text.empty() ? "" : "; ") + p.text;
    r.pattern = text.empty() ? "nothing of the pattern: " + r.parts.back().text : text;
    r.parts.erase(std::remove_if(r.parts.begin(), r.parts.end(), [](const Part& p) { return p.weight <= 0.1; }), r.parts.end());
}

}  // namespace

double chanceUp(const double* inputs) { return sigmoid(logOdds(M::kUp, inputs)); }
double chanceDown(const double* inputs) { return sigmoid(logOdds(M::kDown, inputs)); }

Reading read(const std::vector<Candle>& hourly, int at) {
    Reading r;
    const int n = static_cast<int>(hourly.size());
    const int R = at < 0 ? n - 1 : std::min(at, n - 1);
    if (R < 0) {
        r.error = "no bars";
        return r;
    }
    r.barTime = hourly[static_cast<size_t>(R)].t;
    r.price = hourly[static_cast<size_t>(R)].c;
    if (R < kNeedHours - 1) {
        r.error = "too little history: it reads 30 days of 1h bars (" + std::to_string(R + 1) + " of " + std::to_string(kNeedHours) + ")";
        return r;
    }
    Sums S(hourly);
    double s168 = 0, q24 = 0;
    if (!inputsAt(hourly, S, R, r.inputs, &s168, &q24)) {
        r.error = "its bars have gaps or zero prices";
        return r;
    }
    r.turnover24h = q24;
    r.movePct = s168 * std::sqrt(24.0) * 100.0;
    r.up = chanceUp(r.inputs);
    r.down = chanceDown(r.inputs);
    describe(r);
    r.ok = true;
    if (q24 < kMinTurnover) r.error = "too quiet: " + fmt(q24 / 1e6, 1) + "M USDT in 24 h (the radar was measured on 2M and up)";
    return r;
}

std::vector<Candle> toHourly(const std::vector<Candle>& c, bool* ok) {
    if (ok) *ok = true;
    if (c.size() < 2) return c;
    double step = 1e18;
    for (size_t i = 1; i < c.size(); ++i)
        if (c[i].t > c[i - 1].t) step = std::min(step, c[i].t - c[i - 1].t);
    if (step >= 3599 && step <= 3601) return c;
    if (step > 3600 || std::fmod(3600.0, step) > 1e-6) {
        if (ok) *ok = false;
        return {};
    }
    const int per = static_cast<int>(std::lround(3600.0 / step));
    std::vector<Candle> out;
    Candle cur;
    int count = 0;
    double hour = -1;
    auto flush = [&] {
        if (count == per) out.push_back(cur);
    };
    for (const auto& k : c) {
        const double hr = std::floor(k.t / 3600.0) * 3600.0;
        if (hr != hour) {
            if (hour >= 0) flush();
            hour = hr;
            cur = k;
            cur.t = hr;
            count = 1;
            continue;
        }
        cur.h = std::max(cur.h, k.h);
        cur.l = std::min(cur.l, k.l);
        cur.c = k.c;
        cur.v += k.v;
        cur.turnover += k.turnover;
        ++count;
    }
    if (hour >= 0) flush();
    return out;
}

Series series(const std::vector<Candle>& c) {
    Series s;
    s.up.assign(c.size(), kNaN);
    s.down.assign(c.size(), kNaN);
    bool ok = true;
    std::vector<Candle> h = toHourly(c, &ok);
    if (!ok) {
        s.hourly = false;
        return s;
    }
    while (!h.empty() && h.back().t + 3600.0 > nowSeconds()) h.pop_back();  // an hour still forming is not read
    if (static_cast<int>(h.size()) < kNeedHours) return s;
    Sums S(h);
    std::map<double, std::pair<double, double>> byClose;  // close time of the hour -> chances
    for (int R = kNeedHours - 1; R < static_cast<int>(h.size()); ++R) {
        double x[16];
        if (!inputsAt(h, S, R, x, nullptr, nullptr)) continue;
        byClose[h[static_cast<size_t>(R)].t + 3600.0] = {chanceUp(x), chanceDown(x)};
    }
    if (byClose.empty()) return s;
    double step = c.size() > 1 ? c[1].t - c[0].t : 3600;
    for (size_t i = 1; i < c.size(); ++i)
        if (c[i].t > c[i - 1].t) step = std::min(step, c[i].t - c[i - 1].t);
    for (size_t i = 0; i < c.size(); ++i) {
        const double closeT = c[i].t + step;
        auto it = byClose.upper_bound(closeT + 1e-6);  // the last hour closed by this bar's close
        if (it == byClose.begin()) continue;
        --it;
        if (closeT - it->first >= 3600.0) continue;  // a gap: no hour closed recently
        s.up[i] = it->second.first;
        s.down[i] = it->second.second;
    }
    return s;
}

std::string chanceText(double p) {
    if (!(p >= 0)) return "-";
    if (p < 0.01) return "<1%";
    return fmt(std::floor(p * 100.0), 0) + "%";
}

double stopFor(double price, double movePct, double stopMoves) { return price * std::exp(-stopMoves * movePct / 100.0); }

}  // namespace cw::gainers
