#include "indicators/forecast.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "indicators/forecast_model.hpp"

namespace cw::forecast {
namespace {

using V = std::vector<double>;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
static_assert(model::kInputs == kInputs && model::kHorizons == kAhead, "forecast model does not match the chart");

inline bool fin(double x) { return std::isfinite(x); }
V nanv(size_t n) { return V(n, kNaN); }

// Exponential smoothing seeded with the first known value; an unknown value carries the last one.
V ewm(const V& x, double a) {
    V o = nanv(x.size());
    bool started = false;
    double y = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        if (!started) {
            if (!fin(x[i])) continue;
            y = x[i];
            started = true;
        } else if (fin(x[i])) {
            y = (1 - a) * y + a * x[i];
        }
        o[i] = y;
    }
    return o;
}
V ema(const V& x, int n) { return ewm(x, 2.0 / (n + 1.0)); }
V rma(const V& x, int n) { return ewm(x, 1.0 / n); }

// A function of the last n values, NaN unless all n are known.
template <class F>
V rolling(const V& x, int n, F f) {
    V o = nanv(x.size());
    int bad = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        if (!fin(x[i])) ++bad;
        if (i >= static_cast<size_t>(n) && !fin(x[i - n])) --bad;
        if (i + 1 >= static_cast<size_t>(n) && bad == 0) o[i] = f(&x[i + 1 - n], n);
    }
    return o;
}
V rsum(const V& x, int n) {
    return rolling(x, n, [](const double* p, int m) {
        double s = 0;
        for (int k = 0; k < m; ++k) s += p[k];
        return s;
    });
}
V sma(const V& x, int n) {
    V s = rsum(x, n);
    for (double& v : s) v /= n;
    return s;
}
V rstd(const V& x, int n) {
    return rolling(x, n, [](const double* p, int m) {
        double mean = 0;
        for (int k = 0; k < m; ++k) mean += p[k];
        mean /= m;
        double ss = 0;
        for (int k = 0; k < m; ++k) ss += (p[k] - mean) * (p[k] - mean);
        return std::sqrt(ss / m);
    });
}
V rmax(const V& x, int n) {
    return rolling(x, n, [](const double* p, int m) { return *std::max_element(p, p + m); });
}
V rmin(const V& x, int n) {
    return rolling(x, n, [](const double* p, int m) { return *std::min_element(p, p + m); });
}
V sh(const V& x, int k) {
    V o = nanv(x.size());
    for (size_t i = static_cast<size_t>(k); i < x.size(); ++i) o[i] = x[i - k];
    return o;
}
V ffill(const V& x) {
    V o = x;
    double last = kNaN;
    for (double& v : o) {
        if (fin(v)) last = v;
        else v = last;
    }
    return o;
}
inline double safe(double a, double b) { return std::fabs(b) > 0 ? a / b : kNaN; }
template <class F>
V map(size_t n, F f) {
    V o(n);
    for (size_t i = 0; i < n; ++i) o[i] = f(i);
    return o;
}
// exp(-bars since the last true / decay), 0 before the first.
V decayed(const std::vector<char>& evt, double decay) {
    V o(evt.size(), 0.0);
    long last = -1;
    for (size_t i = 0; i < evt.size(); ++i) {
        if (evt[i]) last = static_cast<long>(i);
        if (last >= 0) o[i] = std::exp(-(static_cast<double>(i) - last) / decay);
    }
    return o;
}

struct Structure {
    V trend, brk, choch, toHigh, toLow;
    std::vector<Swing> swings;
    std::vector<Break> breaks;
};

// Swings of k bars each side (known k bars after they happen), their order, and closes through them.
Structure structure(const V& H, const V& L, const V& C, const V& atr, int k) {
    const size_t n = C.size();
    const int w = 2 * k + 1;
    V mx = rmax(H, w), mn = rmin(L, w), hk = sh(H, k), lk = sh(L, k);
    std::vector<char> ph(n), pl(n);
    V vh = nanv(n), vl = nanv(n), bh = nanv(n), bl = nanv(n);
    for (size_t i = 0; i < n; ++i) {
        ph[i] = fin(mx[i]) && mx[i] == hk[i];
        pl[i] = fin(mn[i]) && mn[i] == lk[i];
        if (ph[i]) { vh[i] = hk[i]; bh[i] = static_cast<double>(i - k); }
        if (pl[i]) { vl[i] = lk[i]; bl[i] = static_cast<double>(i - k); }
    }
    V lastH = ffill(vh), lastL = ffill(vl), lastHBar = ffill(bh), lastLBar = ffill(bl);
    V lastH1 = sh(lastH, 1), lastL1 = sh(lastL, 1), C1 = sh(C, 1);
    V prevH = ffill(map(n, [&](size_t i) { return ph[i] ? lastH1[i] : kNaN; }));
    V prevL = ffill(map(n, [&](size_t i) { return pl[i] ? lastL1[i] : kNaN; }));
    Structure s;
    s.trend = map(n, [&](size_t i) {
        return (lastH[i] > prevH[i] && lastL[i] > prevL[i]) ? 1.0 : (lastH[i] < prevH[i] && lastL[i] < prevL[i]) ? -1.0 : 0.0;
    });
    V ev = map(n, [&](size_t i) {
        bool bu = C[i] > lastH[i] && !(C1[i] > lastH1[i]);
        bool bd = C[i] < lastL[i] && !(C1[i] < lastL1[i]);
        return bu ? 1.0 : bd ? -1.0 : kNaN;
    });
    V last = ffill(ev), last1 = sh(last, 1);
    V prev = ffill(map(n, [&](size_t i) { return fin(ev[i]) ? last1[i] : kNaN; }));
    V ch = map(n, [&](size_t i) { return fin(ev[i]) ? (prev[i] == -ev[i] ? ev[i] : 0.0) : kNaN; });
    V lastCh = ffill(ch);
    s.brk.assign(n, 0.0);
    s.choch.assign(n, 0.0);
    long since = -1;
    for (size_t i = 0; i < n; ++i) {
        if (fin(ev[i])) since = static_cast<long>(i);
        if (since < 0) continue;
        double dec = std::exp(-(static_cast<double>(i) - since) / 20.0);
        s.brk[i] = fin(last[i]) ? last[i] * dec : 0.0;
        s.choch[i] = fin(lastCh[i]) ? lastCh[i] * dec : 0.0;
    }
    s.toHigh = map(n, [&](size_t i) { double v = safe(lastH[i] - C[i], atr[i]); return fin(v) ? std::clamp(v, -10.0, 20.0) : v; });
    s.toLow = map(n, [&](size_t i) { double v = safe(C[i] - lastL[i], atr[i]); return fin(v) ? std::clamp(v, -10.0, 20.0) : v; });
    for (size_t i = 0; i < n; ++i) {
        if (ph[i]) {
            Swing sw{i - k, hk[i], true, 0};
            if (fin(lastH1[i])) sw.label = hk[i] > lastH1[i] ? 1 : 2;
            s.swings.push_back(sw);
        }
        if (pl[i]) {
            Swing sw{i - k, lk[i], false, 0};
            if (fin(lastL1[i])) sw.label = lk[i] > lastL1[i] ? 3 : 4;
            s.swings.push_back(sw);
        }
        if (fin(ev[i])) {
            Break b;
            b.bar = i;
            b.dir = ev[i] > 0 ? 1 : -1;
            b.level = b.dir > 0 ? lastH[i] : lastL[i];
            double fb = b.dir > 0 ? lastHBar[i] : lastLBar[i];
            b.from = fin(fb) ? static_cast<size_t>(fb) : i;
            b.choch = ch[i] != 0;
            s.breaks.push_back(b);
        }
    }
    return s;
}

struct Built {
    V R;                       // n x kInputs
    V sig, close;
    std::vector<int8_t> phase;
    Structure major;
    std::vector<Event> events;
};

Built build(const std::vector<Candle>& c) {
    const size_t n = c.size();
    Built b;
    V O(n), H(n), L(n), C(n), Vol(n);
    for (size_t i = 0; i < n; ++i) {
        O[i] = c[i].o; H[i] = c[i].h; L[i] = c[i].l; C[i] = c[i].c;
        Vol[i] = c[i].turnover > 0 ? c[i].turnover : c[i].v;
    }
    V pc = sh(C, 1);
    V tr = map(n, [&](size_t i) {
        if (!fin(pc[i])) return H[i] - L[i];
        return std::fmax(H[i] - L[i], std::fmax(std::fabs(H[i] - pc[i]), std::fabs(L[i] - pc[i])));
    });
    V atr = rma(tr, 14);
    V lr = map(n, [&](size_t i) { return std::log(C[i] / pc[i]); });
    V sig = rstd(lr, 100);
    std::vector<V> F(kInputs);
    // Trend
    V e20 = ema(C, 20), e50 = ema(C, 50), e200 = ema(C, 200), e20s = sh(e20, 5);
    F[0] = map(n, [&](size_t i) { return safe(C[i] - e20[i], atr[i]); });
    F[1] = map(n, [&](size_t i) { return safe(C[i] - e50[i], atr[i]); });
    F[2] = map(n, [&](size_t i) { return safe(C[i] - e200[i], atr[i]); });
    F[3] = map(n, [&](size_t i) { return safe(e20[i] - e20s[i], atr[i]); });
    F[4] = map(n, [&](size_t i) { return safe(e50[i] - e200[i], atr[i]); });
    V e12 = ema(C, 12), e26 = ema(C, 26);
    V ml = map(n, [&](size_t i) { return e12[i] - e26[i]; });
    V msig = ema(ml, 9);
    F[5] = map(n, [&](size_t i) { return safe(ml[i], atr[i]); });
    F[6] = map(n, [&](size_t i) { return safe(ml[i] - msig[i], atr[i]); });
    {  // Supertrend (10, 3)
        V a10 = rma(tr, 10);
        F[7].assign(n, 0.0);
        double fu = kNaN, fl = kNaN;
        int d = 0;
        for (size_t i = 0; i < n; ++i) {
            double hl2 = (H[i] + L[i]) / 2, bu = hl2 + 3 * a10[i], bl = hl2 - 3 * a10[i];
            if (!fin(bu)) { fu = fl = kNaN; d = 0; continue; }
            if (!fin(fu)) {
                fu = bu; fl = bl; d = C[i] >= hl2 ? 1 : -1;
            } else if (i > 0) {
                double p = C[i - 1];
                fu = (bu < fu || p > fu) ? bu : fu;
                fl = (bl > fl || p < fl) ? bl : fl;
                if (d == 1 && C[i] < fl) d = -1;
                else if (d == -1 && C[i] > fu) d = 1;
            }
            F[7][i] = d;
        }
    }
    {  // Parabolic SAR (0.02, 0.02, 0.2): which side of it the close is
        F[8].assign(n, 0.0);
        bool up = false;
        double af = 0.02, ep = kNaN, sar = kNaN;
        for (size_t i = 2; i < n; ++i) {
            if (!fin(sar)) {
                up = C[i - 1] >= C[i - 2];
                ep = up ? std::fmax(H[i - 2], H[i - 1]) : std::fmin(L[i - 2], L[i - 1]);
                sar = up ? std::fmin(L[i - 2], L[i - 1]) : std::fmax(H[i - 2], H[i - 1]);
                af = 0.02;
            } else {
                double s = sar + af * (ep - sar);
                s = up ? std::fmin(s, std::fmin(L[i - 1], L[i - 2])) : std::fmax(s, std::fmax(H[i - 1], H[i - 2]));
                bool flipd = up && L[i] < s, flipu = !up && H[i] > s;
                bool newhi = up && !flipd && H[i] > ep, newlo = !up && !flipu && L[i] < ep;
                if (flipd || flipu) s = ep;
                ep = flipd ? L[i] : flipu ? H[i] : newhi ? H[i] : newlo ? L[i] : ep;
                af = (flipd || flipu) ? 0.02 : (newhi || newlo) ? std::fmin(af + 0.02, 0.2) : af;
                if (flipd) up = false;
                else if (flipu) up = true;
                sar = s;
            }
            F[8][i] = !fin(sar) ? 0.0 : (C[i] > sar ? 1.0 : -1.0);
        }
    }
    {  // Ichimoku: the side of the cloud, and Tenkan against Kijun
        V h9 = rmax(H, 9), l9 = rmin(L, 9), h26 = rmax(H, 26), l26 = rmin(L, 26), h52 = rmax(H, 52), l52 = rmin(L, 52);
        V tk = map(n, [&](size_t i) { return (h9[i] + l9[i]) / 2; });
        V kj = map(n, [&](size_t i) { return (h26[i] + l26[i]) / 2; });
        V sa = sh(map(n, [&](size_t i) { return (tk[i] + kj[i]) / 2; }), 26);
        V sb = sh(map(n, [&](size_t i) { return (h52[i] + l52[i]) / 2; }), 26);
        F[9] = map(n, [&](size_t i) {
            double top = std::fmax(sa[i], sb[i]), bot = std::fmin(sa[i], sb[i]);
            if (!fin(top)) return kNaN;
            return C[i] > top ? 1.0 : C[i] < bot ? -1.0 : 0.0;
        });
        F[10] = map(n, [&](size_t i) { return safe(tk[i] - kj[i], atr[i]); });
    }
    {  // ADX and +DI/-DI (14)
        V pdm(n, kNaN), mdm(n, kNaN), trA(n, kNaN);
        for (size_t i = 1; i < n; ++i) {
            double up = H[i] - H[i - 1], dn = L[i - 1] - L[i];
            pdm[i] = (up > dn && up > 0) ? up : 0.0;
            mdm[i] = (dn > up && dn > 0) ? dn : 0.0;
            trA[i] = tr[i];
        }
        V atrA = rma(trA, 14), sp = rma(pdm, 14), sm = rma(mdm, 14);
        V pdi = map(n, [&](size_t i) { return 100 * safe(sp[i], atrA[i]); });
        V mdi = map(n, [&](size_t i) { return 100 * safe(sm[i], atrA[i]); });
        V dx = map(n, [&](size_t i) { return 100 * safe(std::fabs(pdi[i] - mdi[i]), pdi[i] + mdi[i]); });
        V adx = rma(dx, 14);
        F[11] = map(n, [&](size_t i) { return adx[i] / 100; });
        F[12] = map(n, [&](size_t i) { return (pdi[i] - mdi[i]) / 100; });
    }
    for (int k = 0; k < 2; ++k) {  // Donchian 20 and 55
        int len = k == 0 ? 20 : 55;
        V hh = rmax(H, len), ll = rmin(L, len);
        F[13 + k] = map(n, [&](size_t i) { return safe(C[i] - ll[i], hh[i] - ll[i]) - 0.5; });
    }
    // Momentum
    V r14;
    {
        V g(n, kNaN), ls(n, kNaN);
        for (size_t i = 1; i < n; ++i) {
            double d = C[i] - C[i - 1];
            if (!fin(d)) continue;
            g[i] = d > 0 ? d : 0.0;
            ls[i] = d < 0 ? -d : 0.0;
        }
        V ag = rma(g, 14), al = rma(ls, 14);
        r14 = map(n, [&](size_t i) { return 100 - 100 / (1 + safe(ag[i], al[i])); });
    }
    F[15] = map(n, [&](size_t i) { return (r14[i] - 50) / 50; });
    {
        V lo = rmin(r14, 14), hi = rmax(r14, 14);
        V k = sma(map(n, [&](size_t i) { return 100 * safe(r14[i] - lo[i], hi[i] - lo[i]); }), 3);
        F[16] = map(n, [&](size_t i) { return (k[i] - 50) / 50; });
    }
    V hh14 = rmax(H, 14), ll14 = rmin(L, 14);
    {
        V k = sma(map(n, [&](size_t i) { return 100 * safe(C[i] - ll14[i], hh14[i] - ll14[i]); }), 3);
        F[17] = map(n, [&](size_t i) { return (k[i] - 50) / 50; });
    }
    F[18] = map(n, [&](size_t i) { return (-100 * safe(hh14[i] - C[i], hh14[i] - ll14[i]) + 50) / 50; });
    V tp = map(n, [&](size_t i) { return (H[i] + L[i] + C[i]) / 3; });
    {
        V mtp = sma(tp, 20);
        F[19] = map(n, [&](size_t i) {
            if (!fin(mtp[i]) || i < 19) return kNaN;
            double mad = 0;
            for (int k = 0; k < 20; ++k) mad += std::fabs(tp[i - k] - mtp[i]);
            mad /= 20;
            return safe(tp[i] - mtp[i], 0.015 * mad) / 200;
        });
    }
    {
        const int spans[5] = {1, 4, 24, 72, 168};
        for (int s = 0; s < 5; ++s) {
            int k = spans[s];
            V ck = sh(C, k);
            F[20 + s] = map(n, [&](size_t i) { return safe(std::log(C[i] / ck[i]), sig[i] * std::sqrt(static_cast<double>(k))); });
        }
    }
    V m20 = sma(C, 20), s20 = rstd(C, 20);
    F[25] = map(n, [&](size_t i) { return safe(C[i] - (m20[i] - 2 * s20[i]), 4 * s20[i]) - 0.5; });
    {
        V bw = map(n, [&](size_t i) { return safe(4 * s20[i], m20[i]); });
        V mbw = sma(bw, 120);
        F[26] = map(n, [&](size_t i) { return std::log(safe(bw[i], mbw[i])); });
    }
    // Volume
    {
        V pos(n, 0.0), neg(n, 0.0);
        for (size_t i = 1; i < n; ++i) {
            double d = tp[i] - tp[i - 1];
            if (d > 0) pos[i] = tp[i] * Vol[i];
            else if (d < 0) neg[i] = tp[i] * Vol[i];
        }
        V pmf = rsum(pos, 14), nmf = rsum(neg, 14);
        F[27] = map(n, [&](size_t i) { return (100 - 100 / (1 + safe(pmf[i], nmf[i])) - 50) / 50; });
    }
    V v20 = rsum(Vol, 20);
    {
        V obv(n, 0.0);
        double acc = 0;
        for (size_t i = 0; i < n; ++i) {
            double d = i > 0 ? C[i] - C[i - 1] : 0.0;
            if (!fin(d)) d = 0;
            acc += (d > 0 ? 1.0 : d < 0 ? -1.0 : 0.0) * (fin(Vol[i]) ? Vol[i] : 0.0);
            obv[i] = acc;
        }
        V ob20 = sh(obv, 20);
        F[28] = map(n, [&](size_t i) { return safe(obv[i] - ob20[i], v20[i]); });
    }
    {
        V mfv = map(n, [&](size_t i) { return (H[i] > L[i] ? safe((C[i] - L[i]) - (H[i] - C[i]), H[i] - L[i]) : 0.0) * Vol[i]; });
        V s = rsum(mfv, 20);
        F[29] = map(n, [&](size_t i) { return safe(s[i], v20[i]); });
    }
    V volz;
    {
        V mv = sma(Vol, 100);
        volz = map(n, [&](size_t i) { return std::log(safe(Vol[i], mv[i])); });
        F[30] = volz;
    }
    {
        V pv = rsum(map(n, [&](size_t i) { return tp[i] * Vol[i]; }), 24), v24 = rsum(Vol, 24);
        F[31] = map(n, [&](size_t i) { return safe(C[i] - safe(pv[i], v24[i]), atr[i]); });
    }
    // Volatility and the candle
    {
        V a100 = rma(tr, 100), sd24 = rstd(lr, 24);
        F[32] = map(n, [&](size_t i) { return std::log(safe(atr[i], a100[i])); });
        F[33] = map(n, [&](size_t i) { return std::log(safe(sd24[i], sig[i])); });
    }
    F[34] = map(n, [&](size_t i) { double rg = H[i] - L[i]; return rg > 0 ? (C[i] - O[i]) / rg : 0.0; });
    F[35] = map(n, [&](size_t i) { double rg = H[i] - L[i]; return rg > 0 ? (H[i] - std::fmax(O[i], C[i])) / rg : 0.0; });
    F[36] = map(n, [&](size_t i) { double rg = H[i] - L[i]; return rg > 0 ? (std::fmin(O[i], C[i]) - L[i]) / rg : 0.0; });
    // Market structure
    {
        Structure minor = structure(H, L, C, atr, 3);
        F[37] = std::move(minor.trend); F[38] = std::move(minor.brk); F[39] = std::move(minor.choch);
        b.major = structure(H, L, C, atr, 8);
        F[40] = b.major.trend; F[41] = b.major.brk; F[42] = b.major.choch;
        F[43] = b.major.toHigh; F[44] = b.major.toLow;
    }
    // Wyckoff
    {
        const int W = 60;
        V rhi = sh(rmax(H, W), 1), rlo = sh(rmin(L, W), 1);
        V path = rsum(map(n, [&](size_t i) { return std::fabs(C[i] - pc[i]); }), W);
        V cW = sh(C, W), c2W = sh(C, 2 * W);
        V er = map(n, [&](size_t i) { return safe(std::fabs(C[i] - cW[i]), path[i]); });
        V prior = map(n, [&](size_t i) { return safe(std::log(cW[i] / c2W[i]), sig[i] * std::sqrt(static_cast<double>(W))); });
        b.phase.assign(n, NoPhase);
        for (int k = 45; k <= 48; ++k) F[k] = nanv(n);
        for (size_t i = 0; i < n; ++i) {
            if (!fin(er[i]) || !fin(prior[i])) continue;
            bool rng = er[i] < 0.3;
            double mv = std::log(C[i] / cW[i]);
            bool acc = rng && prior[i] < 0, dis = rng && prior[i] >= 0, mup = !rng && mv > 0, mdn = !rng && !(mv > 0);
            F[45][i] = acc; F[46][i] = dis; F[47][i] = mup; F[48][i] = mdn;
            b.phase[i] = acc ? Accumulation : mup ? Markup : dis ? Distribution : Markdown;
        }
        F[49] = map(n, [&](size_t i) {
            double lo = std::fmin(rlo[i], L[i]), hi = std::fmax(rhi[i], H[i]);
            return safe(C[i] - lo, hi - lo) - 0.5;
        });
        F[50] = map(n, [&](size_t i) { return std::log(safe(rhi[i] - rlo[i], atr[i] * std::sqrt(static_cast<double>(W)))); });
        F[51] = map(n, [&](size_t i) { return fin(prior[i]) ? std::clamp(prior[i], -6.0, 6.0) : prior[i]; });
        std::vector<char> spring(n), ut(n), sos(n), sow(n), sc(n), bc(n);
        for (size_t i = 0; i < n; ++i) {
            double z = safe(lr[i], sig[i]);
            spring[i] = L[i] < rlo[i] && C[i] > rlo[i];
            ut[i] = H[i] > rhi[i] && C[i] < rhi[i];
            sos[i] = C[i] > rhi[i] && volz[i] > 0.5;
            sow[i] = C[i] < rlo[i] && volz[i] > 0.5;
            sc[i] = z < -2.5 && volz[i] > 1.0 && prior[i] < 0;
            bc[i] = z > 2.5 && volz[i] > 1.0 && prior[i] > 0;
        }
        F[52] = decayed(spring, 10); F[53] = decayed(ut, 10); F[54] = decayed(sos, 10);
        F[55] = decayed(sow, 10); F[56] = decayed(sc, 10); F[57] = decayed(bc, 10);
        // Events to draw: at most one of a kind per 10 bars.
        const std::vector<char>* ev[6] = {&spring, &ut, &sos, &sow, &sc, &bc};
        long lastAt[6] = {-100, -100, -100, -100, -100, -100};
        for (size_t i = 0; i < n; ++i)
            for (int k = 0; k < 6; ++k) {
                if (!(*ev[k])[i] || static_cast<long>(i) - lastAt[k] < 10) continue;
                lastAt[k] = static_cast<long>(i);
                bool low = k == 0 || k == 3 || k == 4;
                b.events.push_back({i, k + 1, low ? L[i] : H[i]});
            }
    }
    b.R.assign(n * kInputs, kNaN);
    for (int j = 0; j < kInputs; ++j)
        for (size_t i = 0; i < n && i < F[j].size(); ++i) b.R[i * kInputs + j] = F[j][i];
    b.sig = std::move(sig);
    b.close = std::move(C);
    return b;
}

// The inputs scaled as in the fit: an unknown reading counts as its usual value.
void scaled(const double* r, double* z) {
    for (int j = 0; j < kInputs; ++j) {
        double v = r[j];
        if (std::isnan(v)) { z[j] = 0; continue; }
        z[j] = std::clamp((v - model::kMid[j]) / model::kSpread[j], -4.0, 4.0);
    }
}
double horizon(const double* z, int k) {
    double s = model::kBias[k - 1];
    for (int j = 0; j < kInputs; ++j) s += model::kWeight[k - 1][j] * z[j];
    return s;
}
std::string pct(double v, int d = 2) {
    char b[32];
    std::snprintf(b, sizeof b, "%+.*f%%", d, v);
    return b;
}

}  // namespace

const char* phaseName(int p) {
    switch (p) {
        case Accumulation: return "Accumulation";
        case Markup: return "Markup";
        case Distribution: return "Distribution";
        case Markdown: return "Markdown";
        default: return "";
    }
}

const char* eventName(int k) {
    switch (k) {
        case Spring: return "Spring";
        case Upthrust: return "UT";
        case SignOfStrength: return "SOS";
        case SignOfWeakness: return "SOW";
        case SellingClimax: return "SC";
        case BuyingClimax: return "BC";
        default: return "";
    }
}

const char* eventWords(int k) {
    switch (k) {
        case Spring: return "Spring: dipped under the range and closed back inside";
        case Upthrust: return "Upthrust: poked over the range and closed back inside";
        case SignOfStrength: return "Sign of strength: closed over the range on high volume";
        case SignOfWeakness: return "Sign of weakness: closed under the range on high volume";
        case SellingClimax: return "Selling climax: a big down bar on heavy volume after a fall";
        case BuyingClimax: return "Buying climax: a big up bar on heavy volume after a rise";
        default: return "";
    }
}

const char* inputLabel(int j) {
    static const char* const kLabels[kInputs] = {
        "EMA 20 distance", "EMA 50 distance", "EMA 200 distance", "EMA 20 slope", "EMA 50 vs 200", "MACD", "MACD histogram",
        "Supertrend", "Parabolic SAR", "Ichimoku cloud", "Tenkan vs Kijun", "ADX", "+DI vs -DI", "Donchian 20", "Donchian 55",
        "RSI 14", "Stochastic RSI", "Stochastic", "Williams %R", "CCI 20", "Last bar's move", "4-bar move", "24-bar move",
        "72-bar move", "168-bar move", "Bollinger %b", "Bollinger width", "MFI 14", "OBV slope", "CMF 20", "Volume vs normal",
        "VWAP distance", "ATR vs normal", "Noise vs normal", "Candle body", "Upper wick", "Lower wick", "Structure (3): trend",
        "Structure (3): break", "Structure (3): CHoCH", "Structure (8): trend", "Structure (8): break", "Structure (8): CHoCH",
        "Room to swing high", "Room over swing low", "Wyckoff: accumulation", "Wyckoff: distribution", "Wyckoff: markup",
        "Wyckoff: markdown", "Wyckoff: place in range", "Wyckoff: range width", "Wyckoff: move before range", "Wyckoff: spring",
        "Wyckoff: upthrust", "Wyckoff: sign of strength", "Wyckoff: sign of weakness", "Wyckoff: selling climax",
        "Wyckoff: buying climax"};
    return j >= 0 && j < kInputs ? kLabels[j] : "";
}

std::vector<double> readings(const std::vector<Candle>& c) { return build(c).R; }

Output compute(const std::vector<Candle>& c, bool forming) {
    Output o;
    const size_t n = c.size();
    o.phase.assign(n, NoPhase);
    o.z4.assign(n, NAN);
    o.expect4.assign(n, NAN);
    if (n < 3) return o;
    Built b = build(c);
    o.phase = b.phase;
    // the last bar a forecast is made at: the last closed one
    const size_t last = forming ? n - 2 : n - 1;
    double z[kInputs];
    for (size_t i = kWarm; i <= last && i < n; ++i) {
        if (!fin(b.sig[i]) || b.sig[i] <= 0) continue;
        scaled(&b.R[i * kInputs], z);
        o.z4[i] = static_cast<float>(horizon(z, kJudge));
        if (i + kJudge < n) o.expect4[i + kJudge] = static_cast<float>(b.close[i] * std::exp(o.z4[i] * b.sig[i] * 2.0));
    }
    // its record on these bars: closes 4 bars later that are known
    for (size_t i = kWarm; i + kJudge <= last; ++i) {
        if (!std::isfinite(o.z4[i])) continue;
        double mv = std::log(b.close[i + kJudge] / b.close[i]);
        double zz = o.z4[i];
        bool hit = (zz > 0 && mv > 0) || (zz < 0 && mv < 0);
        double miss = mv / (b.sig[i] * 2.0) - zz;
        ++o.record.n;
        o.record.hits += hit;
        o.record.inBand += miss >= model::kBand[kJudge - 1][0] && miss <= model::kBand[kJudge - 1][1];
        if (std::fabs(zz) >= model::kStrong) {
            ++o.record.strongN;
            o.record.strongHits += hit;
        }
    }
    // swings and breaks, Wyckoff events (those after the last closed bar wait for it to close)
    for (const auto& s : b.major.swings)
        if (s.bar + 8 <= last) o.swings.push_back(s);
    // A swing broken again after a close back inside is drawn once, at its first break.
    for (const auto& k : b.major.breaks) {
        if (k.bar > last) continue;
        bool again = false;
        for (auto it = o.breaks.rbegin(); it != o.breaks.rend() && !again && it->bar + 500 >= k.bar; ++it)
            again = it->from == k.from && it->dir == k.dir;
        if (!again) o.breaks.push_back(k);
    }
    for (const auto& e : b.events)
        if (e.bar <= last) o.events.push_back(e);
    if (last < static_cast<size_t>(kWarm) || !fin(b.sig[last]) || b.sig[last] <= 0) {
        o.verdict = "Warming up: the forecast needs " + std::to_string(kWarm) + " bars of history";
        return o;
    }
    o.ok = true;
    o.from = last;
    o.base = b.close[last];
    o.sigma = b.sig[last];
    scaled(&b.R[last * kInputs], z);
    for (int k = 1; k <= kAhead; ++k) {
        double zk = horizon(z, k), s = o.sigma * std::sqrt(static_cast<double>(k));
        o.z[k - 1] = zk;
        o.path[k - 1] = o.base * std::exp(zk * s);
        o.lo[k - 1] = o.base * std::exp((zk + model::kBand[k - 1][0]) * s);
        o.hi[k - 1] = o.base * std::exp((zk + model::kBand[k - 1][1]) * s);
        o.chance[k - 1] = 1.0 / (1.0 + std::exp(-(model::kChance[k - 1][0] + model::kChance[k - 1][1] * zk)));
    }
    const double z4 = o.z[kJudge - 1];
    o.dir = z4 > 0 ? 1 : z4 < 0 ? -1 : 0;
    o.strength = std::fabs(z4) >= model::kStrong ? 2 : std::fabs(z4) >= model::kLean ? 1 : 0;
    o.movePct = (o.path[kJudge - 1] / o.base - 1) * 100;
    // what weighs: by group, and the six readings that move it most
    double gsum[model::kGroups] = {};
    std::vector<std::pair<double, int>> parts;
    for (int j = 0; j < kInputs; ++j) {
        double v = model::kWeight[kJudge - 1][j] * z[j];
        gsum[model::kGroup[j]] += v;
        parts.push_back({v, j});
    }
    for (int g = 0; g < model::kGroups; ++g) o.groups.push_back({model::kGroupNames[g], gsum[g]});
    std::sort(parts.begin(), parts.end(), [](const auto& a, const auto& b2) { return std::fabs(a.first) > std::fabs(b2.first); });
    for (size_t k = 0; k < parts.size() && k < 6; ++k) o.top.push_back({inputLabel(parts[k].second), parts[k].first});
    o.phaseNow = b.phase[last];
    o.trendNow = static_cast<int>(b.R[last * kInputs + 40]);
    if (!o.breaks.empty()) {
        o.lastBreak = o.breaks.back().dir;
        o.lastChoch = o.breaks.back().choch;
    }
    const int ch = static_cast<int>(std::lround(o.chance[kJudge - 1] * 100));
    if (o.strength == 0)
        o.verdict = "No clear lean: the readings cancel out (" + pct(o.movePct) + " expected in 4 bars)";
    else
        o.verdict = std::string(o.strength == 2 ? "Strong lean " : "Leans ") + (o.dir > 0 ? "UP" : "DOWN") + ": " + pct(o.movePct) +
                    " expected in 4 bars, chance it ends higher " + std::to_string(ch) + "%";
    return o;
}

std::vector<double> callSeries(const Output& o) {
    std::vector<double> s(o.z4.size(), 0.0);
    for (size_t i = 0; i < s.size(); ++i)
        if (std::isfinite(o.z4[i]) && std::fabs(o.z4[i]) >= model::kStrong) s[i] = o.z4[i] > 0 ? 1.0 : -1.0;
    return s;
}

}  // namespace cw::forecast
