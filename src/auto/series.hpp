// The pandas column operations the strategies use, value for value (rolling, ewm, diff).
#pragma once

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

#include "core/util.hpp"

namespace cw::series {

using Vec = std::vector<double>;

inline bool ok(double x) { return !std::isnan(x); }

// Series.rolling(k, min_periods).agg, NaN skipped. `f` gets the values in the window.
template <class F>
Vec rolling(const Vec& x, int k, int minPeriods, F f) {
    Vec out(x.size(), kNaN), v;
    for (size_t t = 0; t < x.size(); ++t) {
        v.clear();
        for (size_t i = t + 1 >= static_cast<size_t>(k) ? t + 1 - static_cast<size_t>(k) : 0; i <= t; ++i)
            if (ok(x[i])) v.push_back(x[i]);
        if (!v.empty() && static_cast<int>(v.size()) >= minPeriods) out[t] = f(v);
    }
    return out;
}
inline double sum(const Vec& v) { return std::accumulate(v.begin(), v.end(), 0.0); }
inline double mean(const Vec& v) { return sum(v) / static_cast<double>(v.size()); }
inline double sd(const Vec& v) {
    if (v.size() < 2) return kNaN;
    if (std::all_of(v.begin(), v.end(), [&](double a) { return a == v[0]; })) return 0;
    const double m = mean(v);
    double s = 0;
    for (double a : v) s += (a - m) * (a - m);
    return std::sqrt(s / static_cast<double>(v.size() - 1));
}
inline double median(Vec& v) {
    std::sort(v.begin(), v.end());
    const size_t m = v.size() / 2;
    return v.size() % 2 ? v[m] : (v[m - 1] + v[m]) / 2;
}
inline double maxOf(const Vec& v) { return *std::max_element(v.begin(), v.end()); }

inline double alphaOfHalflife(double hl) { return 1 - std::exp(-std::log(2.0) / hl); }

// Series.ewm(alpha, min_periods).mean(), adjust=True, ignore_na=False.
inline Vec ewmMean(const Vec& x, double alpha, int minPeriods) {
    Vec out(x.size(), kNaN);
    double avg = kNaN, w = 1;
    int n = 0;
    for (size_t t = 0; t < x.size(); ++t) {
        const bool obs = ok(x[t]);
        n += obs;
        if (ok(avg)) {
            w *= 1 - alpha;
            if (obs) {
                avg = (w * avg + x[t]) / (w + 1);
                w += 1;
            }
        } else if (obs) {
            avg = x[t];
        }
        if (n >= std::max(minPeriods, 1)) out[t] = avg;
    }
    return out;
}

// Series.ewm(halflife, min_periods).cov(other), bias=False; cov(x, x) is the variance.
inline Vec ewmCov(const Vec& x, const Vec& y, double halflife, int minPeriods) {
    const double keep = 1 - alphaOfHalflife(halflife);
    Vec out(x.size(), kNaN);
    double mx = kNaN, my = kNaN, cov = 0, sw = 1, sw2 = 1, w = 1;
    int n = 0;
    for (size_t t = 0; t < x.size(); ++t) {
        const bool obs = ok(x[t]) && ok(y[t]);
        n += obs;
        if (ok(mx)) {
            sw *= keep;
            sw2 *= keep * keep;
            w *= keep;
            if (obs) {
                const double ox = mx, oy = my;
                mx = (w * ox + x[t]) / (w + 1);
                my = (w * oy + y[t]) / (w + 1);
                cov = (w * (cov + (ox - mx) * (oy - my)) + (x[t] - mx) * (y[t] - my)) / (w + 1);
                sw += 1;
                sw2 += 1;
                w += 1;
            }
        } else if (obs) {
            mx = x[t];
            my = y[t];
        }
        if (n >= std::max(minPeriods, 1)) {
            const double num = sw * sw, den = num - sw2;
            if (den > 0) out[t] = num / den * cov;
        }
    }
    return out;
}

inline Vec diff(const Vec& x, int k) {
    Vec out(x.size(), kNaN);
    for (size_t t = static_cast<size_t>(k); t < x.size(); ++t) out[t] = x[t] - x[t - static_cast<size_t>(k)];
    return out;
}

}  // namespace cw::series
