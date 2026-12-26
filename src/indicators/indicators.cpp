#include "indicators/indicators.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>

#include "core/util.hpp"
#include "indicators/proof.hpp"
#include "indicators/tide.hpp"
#include "indicators/compass.hpp"
#include "indicators/gainers.hpp"
#include "indicators/levels.hpp"
#include "indicators/patterns.hpp"
#include "indicators/elliott.hpp"
#include "indicators/turtle.hpp"
#include "indicators/methods.hpp"
#include "indicators/forecast.hpp"
#include "indicators/odds.hpp"

namespace cw::ind {

namespace {

Series nanSeries(size_t n) { return Series(n, kNaN); }

size_t firstValid(const Series& s) {
    for (size_t i = 0; i < s.size(); ++i)
        if (isNum(s[i])) return i;
    return s.size();
}

// Exponential smoothing with a given alpha, seeded by the SMA of the first
// n valid values. NaNs after the seed keep the previous value.
Series smooth(const Series& src, int n, double alpha) {
    Series out = nanSeries(src.size());
    if (n < 1) return out;
    size_t f = firstValid(src);
    if (f + n > src.size()) return out;
    double sum = 0;
    for (size_t i = f; i < f + n; ++i) {
        if (!isNum(src[i])) return out;
        sum += src[i];
    }
    double prev = sum / n;
    out[f + n - 1] = prev;
    for (size_t i = f + n; i < src.size(); ++i) {
        if (isNum(src[i])) prev = alpha * src[i] + (1 - alpha) * prev;
        out[i] = prev;
    }
    return out;
}

}  // namespace

// ---- Extraction -----------------------------------------------------------------

Series closes(const std::vector<Candle>& c) {
    Series s(c.size());
    for (size_t i = 0; i < c.size(); ++i) s[i] = c[i].c;
    return s;
}
Series highs(const std::vector<Candle>& c) {
    Series s(c.size());
    for (size_t i = 0; i < c.size(); ++i) s[i] = c[i].h;
    return s;
}
Series lows(const std::vector<Candle>& c) {
    Series s(c.size());
    for (size_t i = 0; i < c.size(); ++i) s[i] = c[i].l;
    return s;
}
Series volumes(const std::vector<Candle>& c) {
    Series s(c.size());
    for (size_t i = 0; i < c.size(); ++i) s[i] = c[i].v;
    return s;
}
Series typicalPrice(const std::vector<Candle>& c) {
    Series s(c.size());
    for (size_t i = 0; i < c.size(); ++i) s[i] = (c[i].h + c[i].l + c[i].c) / 3.0;
    return s;
}

// ---- Moving averages ------------------------------------------------------------

Series sma(const Series& src, int n) {
    Series out = nanSeries(src.size());
    if (n < 1) return out;
    double sum = 0;
    int nans = 0;
    for (size_t i = 0; i < src.size(); ++i) {
        if (isNum(src[i])) sum += src[i];
        else ++nans;
        if (i >= static_cast<size_t>(n)) {
            double old = src[i - n];
            if (isNum(old)) sum -= old;
            else --nans;
        }
        if (i + 1 >= static_cast<size_t>(n) && nans == 0) out[i] = sum / n;
    }
    return out;
}

Series ema(const Series& src, int n) { return smooth(src, n, 2.0 / (n + 1.0)); }
Series rma(const Series& src, int n) { return smooth(src, n, 1.0 / n); }

Series wma(const Series& src, int n) {
    Series out = nanSeries(src.size());
    if (n < 1) return out;
    double denom = n * (n + 1) / 2.0;
    for (size_t i = static_cast<size_t>(n - 1); i < src.size(); ++i) {
        double sum = 0;
        bool ok = true;
        for (int k = 0; k < n; ++k) {
            double v = src[i - k];
            if (!isNum(v)) {
                ok = false;
                break;
            }
            sum += v * (n - k);
        }
        if (ok) out[i] = sum / denom;
    }
    return out;
}

Series hma(const Series& src, int n) {
    if (n < 2) return wma(src, 1);
    Series half = wma(src, n / 2);
    Series full = wma(src, n);
    Series diff = nanSeries(src.size());
    for (size_t i = 0; i < src.size(); ++i)
        if (isNum(half[i]) && isNum(full[i])) diff[i] = 2 * half[i] - full[i];
    return wma(diff, std::max(1, static_cast<int>(std::lround(std::sqrt(static_cast<double>(n))))));
}

Series stdev(const Series& src, int n) {
    Series out = nanSeries(src.size());
    Series mean = sma(src, n);
    for (size_t i = 0; i < src.size(); ++i) {
        if (!isNum(mean[i])) continue;
        double acc = 0;
        for (int k = 0; k < n; ++k) {
            double d = src[i - k] - mean[i];
            acc += d * d;
        }
        out[i] = std::sqrt(acc / n);
    }
    return out;
}

Series highest(const Series& src, int n) {
    Series out = nanSeries(src.size());
    for (size_t i = static_cast<size_t>(std::max(0, n - 1)); i < src.size(); ++i) {
        double m = -INFINITY;
        for (int k = 0; k < n; ++k) m = std::max(m, src[i - k]);
        out[i] = m;
    }
    return out;
}

Series lowest(const Series& src, int n) {
    Series out = nanSeries(src.size());
    for (size_t i = static_cast<size_t>(std::max(0, n - 1)); i < src.size(); ++i) {
        double m = INFINITY;
        for (int k = 0; k < n; ++k) m = std::min(m, src[i - k]);
        out[i] = m;
    }
    return out;
}

// ---- Volatility / momentum -----------------------------------------------------

Series trueRange(const std::vector<Candle>& c) {
    Series tr(c.size());
    for (size_t i = 0; i < c.size(); ++i) {
        if (i == 0) {
            tr[i] = c[i].h - c[i].l;
            continue;
        }
        double pc = c[i - 1].c;
        tr[i] = std::max({c[i].h - c[i].l, std::fabs(c[i].h - pc), std::fabs(c[i].l - pc)});
    }
    return tr;
}

Series atr(const std::vector<Candle>& c, int n) { return rma(trueRange(c), n); }

Series rsi(const Series& src, int n) {
    Series out = nanSeries(src.size());
    if (n < 1 || src.size() <= static_cast<size_t>(n)) return out;
    double gain = 0, loss = 0;
    for (int i = 1; i <= n; ++i) {
        double d = src[i] - src[i - 1];
        if (d > 0) gain += d;
        else loss -= d;
    }
    gain /= n;
    loss /= n;
    auto value = [](double g, double l) {
        if (l == 0) return g == 0 ? 50.0 : 100.0;
        return 100.0 - 100.0 / (1.0 + g / l);
    };
    out[n] = value(gain, loss);
    for (size_t i = n + 1; i < src.size(); ++i) {
        double d = src[i] - src[i - 1];
        double g = d > 0 ? d : 0;
        double l = d < 0 ? -d : 0;
        gain = (gain * (n - 1) + g) / n;
        loss = (loss * (n - 1) + l) / n;
        out[i] = value(gain, loss);
    }
    return out;
}

MacdOut macd(const Series& src, int fast, int slow, int signal) {
    MacdOut m;
    Series ef = ema(src, fast), es = ema(src, slow);
    m.macd = nanSeries(src.size());
    for (size_t i = 0; i < src.size(); ++i)
        if (isNum(ef[i]) && isNum(es[i])) m.macd[i] = ef[i] - es[i];
    m.signal = ema(m.macd, signal);
    m.hist = nanSeries(src.size());
    for (size_t i = 0; i < src.size(); ++i)
        if (isNum(m.macd[i]) && isNum(m.signal[i])) m.hist[i] = m.macd[i] - m.signal[i];
    return m;
}

BandsOut bollinger(const Series& src, int n, double k) {
    BandsOut b;
    b.mid = sma(src, n);
    Series sd = stdev(src, n);
    b.upper = nanSeries(src.size());
    b.lower = nanSeries(src.size());
    for (size_t i = 0; i < src.size(); ++i) {
        if (!isNum(b.mid[i])) continue;
        b.upper[i] = b.mid[i] + k * sd[i];
        b.lower[i] = b.mid[i] - k * sd[i];
    }
    return b;
}

BandsOut keltner(const std::vector<Candle>& c, int n, int atrLen, double mult) {
    BandsOut b;
    b.mid = ema(closes(c), n);
    Series a = atr(c, atrLen);
    b.upper = nanSeries(c.size());
    b.lower = nanSeries(c.size());
    for (size_t i = 0; i < c.size(); ++i) {
        if (!isNum(b.mid[i]) || !isNum(a[i])) continue;
        b.upper[i] = b.mid[i] + mult * a[i];
        b.lower[i] = b.mid[i] - mult * a[i];
    }
    return b;
}

BandsOut donchian(const std::vector<Candle>& c, int n) {
    BandsOut b;
    b.upper = highest(highs(c), n);
    b.lower = lowest(lows(c), n);
    b.mid = nanSeries(c.size());
    for (size_t i = 0; i < c.size(); ++i)
        if (isNum(b.upper[i])) b.mid[i] = (b.upper[i] + b.lower[i]) / 2;
    return b;
}

Series vwap(const std::vector<Candle>& c) {
    Series out = nanSeries(c.size());
    double pv = 0, vol = 0;
    long day = -1;
    for (size_t i = 0; i < c.size(); ++i) {
        long d = static_cast<long>(std::floor(c[i].t / 86400.0));
        if (d != day) {
            day = d;
            pv = 0;
            vol = 0;
        }
        double tp = (c[i].h + c[i].l + c[i].c) / 3.0;
        pv += tp * c[i].v;
        vol += c[i].v;
        out[i] = vol > 0 ? pv / vol : tp;
    }
    return out;
}

SupertrendOut supertrend(const std::vector<Candle>& c, int atrLen, double mult) {
    SupertrendOut st;
    size_t n = c.size();
    st.up = nanSeries(n);
    st.down = nanSeries(n);
    st.dir.assign(n, 0);
    Series a = atr(c, atrLen);
    double finalUpper = kNaN, finalLower = kNaN;
    int dir = 1;
    for (size_t i = 0; i < n; ++i) {
        if (!isNum(a[i])) continue;
        double hl2 = (c[i].h + c[i].l) / 2;
        double bu = hl2 + mult * a[i];
        double bl = hl2 - mult * a[i];
        if (!isNum(finalUpper)) {
            finalUpper = bu;
            finalLower = bl;
            dir = c[i].c >= hl2 ? 1 : -1;
        } else {
            double pc = c[i - 1].c;
            finalUpper = (bu < finalUpper || pc > finalUpper) ? bu : finalUpper;
            finalLower = (bl > finalLower || pc < finalLower) ? bl : finalLower;
            if (dir == 1 && c[i].c < finalLower) dir = -1;
            else if (dir == -1 && c[i].c > finalUpper) dir = 1;
        }
        st.dir[i] = dir;
        if (dir == 1) st.up[i] = finalLower;
        else st.down[i] = finalUpper;
    }
    return st;
}

Series psar(const std::vector<Candle>& c, double start, double inc, double max) {
    size_t n = c.size();
    Series out = nanSeries(n);
    if (n < 3) return out;
    bool up = c[1].c >= c[0].c;
    double af = start;
    double ep = up ? std::max(c[0].h, c[1].h) : std::min(c[0].l, c[1].l);
    double sar = up ? std::min(c[0].l, c[1].l) : std::max(c[0].h, c[1].h);
    out[1] = sar;
    for (size_t i = 2; i < n; ++i) {
        sar = sar + af * (ep - sar);
        if (up) {
            sar = std::min({sar, c[i - 1].l, c[i - 2].l});
            if (c[i].l < sar) {
                up = false;
                sar = ep;
                ep = c[i].l;
                af = start;
            } else if (c[i].h > ep) {
                ep = c[i].h;
                af = std::min(af + inc, max);
            }
        } else {
            sar = std::max({sar, c[i - 1].h, c[i - 2].h});
            if (c[i].h > sar) {
                up = true;
                sar = ep;
                ep = c[i].h;
                af = start;
            } else if (c[i].l < ep) {
                ep = c[i].l;
                af = std::min(af + inc, max);
            }
        }
        out[i] = sar;
    }
    return out;
}

IchimokuOut ichimoku(const std::vector<Candle>& c, int conv, int base, int spanBLen) {
    IchimokuOut o;
    Series h = highs(c), l = lows(c);
    auto mid = [&](int len) {
        Series hh = highest(h, len), ll = lowest(l, len), m = nanSeries(c.size());
        for (size_t i = 0; i < c.size(); ++i)
            if (isNum(hh[i])) m[i] = (hh[i] + ll[i]) / 2;
        return m;
    };
    o.tenkan = mid(conv);
    o.kijun = mid(base);
    o.spanB = mid(spanBLen);
    o.spanA = nanSeries(c.size());
    for (size_t i = 0; i < c.size(); ++i)
        if (isNum(o.tenkan[i]) && isNum(o.kijun[i])) o.spanA[i] = (o.tenkan[i] + o.kijun[i]) / 2;
    o.chikou = closes(c);
    return o;
}

StochOut stochastic(const std::vector<Candle>& c, int kLen, int kSmooth, int dLen) {
    Series hh = highest(highs(c), kLen), ll = lowest(lows(c), kLen);
    Series raw = nanSeries(c.size());
    for (size_t i = 0; i < c.size(); ++i) {
        if (!isNum(hh[i])) continue;
        double range = hh[i] - ll[i];
        raw[i] = range > 0 ? 100.0 * (c[i].c - ll[i]) / range : 50.0;
    }
    StochOut s;
    s.k = sma(raw, kSmooth);
    s.d = sma(s.k, dLen);
    return s;
}

StochOut stochRsi(const Series& src, int rsiLen, int stochLen, int kSmooth, int dLen) {
    Series r = rsi(src, rsiLen);
    Series raw = nanSeries(src.size());
    for (size_t i = 0; i < src.size(); ++i) {
        if (i + 1 < static_cast<size_t>(stochLen)) continue;
        double hi = -INFINITY, lo = INFINITY;
        bool ok = true;
        for (int k = 0; k < stochLen; ++k) {
            double v = r[i - k];
            if (!isNum(v)) {
                ok = false;
                break;
            }
            hi = std::max(hi, v);
            lo = std::min(lo, v);
        }
        if (!ok) continue;
        raw[i] = hi > lo ? 100.0 * (r[i] - lo) / (hi - lo) : 50.0;
    }
    StochOut s;
    s.k = sma(raw, kSmooth);
    s.d = sma(s.k, dLen);
    return s;
}

AdxOut adx(const std::vector<Candle>& c, int n) {
    size_t sz = c.size();
    Series plusDm(sz, 0.0), minusDm(sz, 0.0);
    for (size_t i = 1; i < sz; ++i) {
        double up = c[i].h - c[i - 1].h;
        double down = c[i - 1].l - c[i].l;
        plusDm[i] = (up > down && up > 0) ? up : 0;
        minusDm[i] = (down > up && down > 0) ? down : 0;
    }
    Series tr = trueRange(c);
    // Skip bar 0 (no previous bar) when smoothing.
    if (sz > 0) {
        plusDm[0] = minusDm[0] = tr[0] = kNaN;
    }
    Series atrS = rma(tr, n), p = rma(plusDm, n), m = rma(minusDm, n);
    AdxOut o;
    o.plusDi = nanSeries(sz);
    o.minusDi = nanSeries(sz);
    Series dx = nanSeries(sz);
    for (size_t i = 0; i < sz; ++i) {
        if (!isNum(atrS[i]) || atrS[i] == 0) continue;
        o.plusDi[i] = 100.0 * p[i] / atrS[i];
        o.minusDi[i] = 100.0 * m[i] / atrS[i];
        double s = o.plusDi[i] + o.minusDi[i];
        dx[i] = s > 0 ? 100.0 * std::fabs(o.plusDi[i] - o.minusDi[i]) / s : 0;
    }
    o.adx = rma(dx, n);
    return o;
}

Series cci(const std::vector<Candle>& c, int n) {
    Series tp = typicalPrice(c);
    Series mean = sma(tp, n);
    Series out = nanSeries(c.size());
    for (size_t i = 0; i < c.size(); ++i) {
        if (!isNum(mean[i])) continue;
        double md = 0;
        for (int k = 0; k < n; ++k) md += std::fabs(tp[i - k] - mean[i]);
        md /= n;
        out[i] = md > 0 ? (tp[i] - mean[i]) / (0.015 * md) : 0;
    }
    return out;
}

Series obv(const std::vector<Candle>& c) {
    Series out(c.size(), 0.0);
    for (size_t i = 1; i < c.size(); ++i) {
        double dirVol = c[i].c > c[i - 1].c ? c[i].v : (c[i].c < c[i - 1].c ? -c[i].v : 0);
        out[i] = out[i - 1] + dirVol;
    }
    return out;
}

Series mfi(const std::vector<Candle>& c, int n) {
    Series tp = typicalPrice(c);
    Series out = nanSeries(c.size());
    for (size_t i = static_cast<size_t>(n); i < c.size(); ++i) {
        double pos = 0, neg = 0;
        for (int k = 0; k < n; ++k) {
            size_t j = i - k;
            double flow = tp[j] * c[j].v;
            if (tp[j] > tp[j - 1]) pos += flow;
            else if (tp[j] < tp[j - 1]) neg += flow;
        }
        out[i] = neg == 0 ? (pos == 0 ? 50.0 : 100.0) : 100.0 - 100.0 / (1.0 + pos / neg);
    }
    return out;
}

Series williamsR(const std::vector<Candle>& c, int n) {
    Series hh = highest(highs(c), n), ll = lowest(lows(c), n);
    Series out = nanSeries(c.size());
    for (size_t i = 0; i < c.size(); ++i) {
        if (!isNum(hh[i])) continue;
        double range = hh[i] - ll[i];
        out[i] = range > 0 ? -100.0 * (hh[i] - c[i].c) / range : -50.0;
    }
    return out;
}

std::vector<Candle> heikinAshi(const std::vector<Candle>& c) {
    std::vector<Candle> ha(c.size());
    for (size_t i = 0; i < c.size(); ++i) {
        Candle& h = ha[i];
        h.t = c[i].t;
        h.v = c[i].v;
        h.turnover = c[i].turnover;
        h.c = (c[i].o + c[i].h + c[i].l + c[i].c) / 4.0;
        h.o = i == 0 ? (c[i].o + c[i].c) / 2.0 : (ha[i - 1].o + ha[i - 1].c) / 2.0;
        h.h = std::max({c[i].h, h.o, h.c});
        h.l = std::min({c[i].l, h.o, h.c});
    }
    return ha;
}

std::vector<Candle> renko(const std::vector<Candle>& c, double box, size_t maxBricks) {
    std::vector<Candle> out;
    if (c.empty() || !(box > 0)) return out;
    double ref = std::round(c.front().c / box) * box;  // anchor to the box grid
    double lo = ref, hi = ref;                          // bounds of the last brick
    int dir = 0;                                        // +1 up, -1 down, 0 none yet
    double vol = 0;
    auto add = [&](double open, double close, const Candle& k) {
        Candle b;
        b.t = k.t;
        b.o = open;
        b.c = close;
        b.h = std::max(open, close);
        b.l = std::min(open, close);
        b.v = vol;
        vol = 0;
        out.push_back(b);
    };
    for (const auto& k : c) {
        vol += k.v;
        const double p = k.c;
        while (out.size() < maxBricks) {
            if (dir >= 0 && p >= hi + box) {  // up: continue (or first brick)
                add(hi, hi + box, k);
                lo = hi;
                hi += box;
                dir = 1;
            } else if (dir <= 0 && p <= lo - box) {  // down: continue (or first brick)
                add(lo, lo - box, k);
                hi = lo;
                lo -= box;
                dir = -1;
            } else if (dir == 1 && p <= lo - box) {  // reversal to down
                add(lo, lo - box, k);
                hi = lo;
                lo -= box;
                dir = -1;
            } else if (dir == -1 && p >= hi + box) {  // reversal to up
                add(hi, hi + box, k);
                lo = hi;
                hi += box;
                dir = 1;
            } else {
                break;
            }
        }
    }
    return out;
}

double renkoAtrBox(const std::vector<Candle>& c, int atrLength) {
    Series a = atr(c, atrLength);
    for (size_t i = a.size(); i-- > 0;)
        if (isNum(a[i]) && a[i] > 0) return a[i];
    return 0;
}

std::vector<Candle> volumeCandles(const std::vector<Candle>& c, double perCandle, std::vector<size_t>* completedAt,
                                  bool includeForming, size_t maxCandles) {
    std::vector<Candle> out;
    if (completedAt) completedAt->clear();
    if (c.empty() || !(perCandle > 0)) return out;
    Candle cur;
    bool open = false;
    double acc = 0;
    for (size_t i = 0; i < c.size() && out.size() < maxCandles; ++i) {
        const Candle& k = c[i];
        if (!open) {
            cur = k;
            open = true;
        } else {
            cur.h = std::max(cur.h, k.h);
            cur.l = std::min(cur.l, k.l);
            cur.c = k.c;
            cur.v += k.v;
            cur.turnover += k.turnover;
        }
        acc += candleVolume(k);
        if (acc >= perCandle) {
            out.push_back(cur);
            if (completedAt) completedAt->push_back(i);
            open = false;
            acc = 0;
        }
    }
    if (open && includeForming && out.size() < maxCandles) {
        out.push_back(cur);
        if (completedAt) completedAt->push_back(c.size() - 1);
    }
    return out;
}

double averageCandleVolume(const std::vector<Candle>& c) {
    if (c.empty()) return 0;
    double sum = 0;
    for (const auto& k : c) sum += candleVolume(k);
    return sum / static_cast<double>(c.size());
}

// ---- Registry ------------------------------------------------------------------

namespace {

constexpr uint32_t kGreen = rgba(38, 194, 129);
constexpr uint32_t kRed = rgba(240, 82, 82);
constexpr uint32_t kOrange = rgba(255, 152, 0);
constexpr uint32_t kGray = rgba(150, 160, 175);

uint32_t withAlpha(uint32_t c, uint8_t a) { return (c & 0x00FFFFFFu) | (uint32_t(a) << 24); }

int P(const std::vector<double>& p, size_t i) { return std::max(1, static_cast<int>(std::lround(p[i]))); }

OutLine line(std::string name, Series v, uint32_t color, float width = 1.5f) {
    OutLine l;
    l.name = std::move(name);
    l.v = std::move(v);
    l.color = color;
    l.width = width;
    return l;
}

// A line for strategies only, and one drawn as steps.
OutLine hidden(std::string name, Series v) {
    OutLine l = line(std::move(name), std::move(v), kGray);
    l.hidden = true;
    return l;
}
OutLine step(std::string name, Series v, uint32_t color, float width) {
    OutLine l = line(std::move(name), std::move(v), color, width);
    l.draw = Draw::Step;
    return l;
}

// Chart patterns: each pattern drawn (its swings dashed, the lines it breaks out of solid,
// green when it broke up, red when it broke down, blue while it waits, named where it broke
// out) and the breakouts for strategies. The newest 250 are drawn.
Output patternsOutput(patterns::Out po) {
    using patterns::Family;
    Output o;
    auto hide = [](OutLine l) {
        l.hidden = true;
        return l;
    };
    const uint32_t kWait = rgba(90, 160, 255);
    o.pathColor = kWait;
    size_t drawn = 0;
    for (auto it = po.patterns.rbegin(); it != po.patterns.rend() && drawn < 250; ++it, ++drawn) {
        const patterns::Pattern& pt = *it;
        const uint32_t col = pt.dir > 0 ? kGreen : pt.dir < 0 ? kRed : kWait;
        OutPath swings;
        swings.bar = pt.bars;
        swings.price = pt.prices;
        swings.color = withAlpha(col, 150);
        swings.width = 1.0f;
        swings.dashed = true;
        o.paths.push_back(std::move(swings));
        auto edge = [&](const patterns::Line& l, bool upper) {
            OutPath e;
            e.bar = {pt.from, pt.end};
            e.price = {l.at(pt.from), l.at(pt.end)};
            e.color = col;
            e.width = 1.6f;
            e.textAbove = upper;
            return e;
        };
        const int want = patterns::expectedDir(pt.kind);
        const bool upSide = pt.dir != 0 ? pt.dir > 0 : want >= 0;  // the line it broke out of, or waits on
        const Family fam = patterns::familyOf(pt.kind);
        const bool necklineOnly = fam == Family::Double || fam == Family::HeadShoulders;
        OutPath up = edge(pt.upper, true), lo = edge(pt.lower, false);
        std::string name = patterns::name(pt.kind);
        if (pt.dir == 0) name += " (waiting)";
        (upSide ? up : lo).text = name;
        if (!necklineOnly || upSide) o.paths.push_back(std::move(up));
        if (!necklineOnly || !upSide) o.paths.push_back(std::move(lo));
    }
    o.lines.push_back(hide(line("Upper line", std::move(po.upper), kWait, 1.4f)));
    o.lines.push_back(hide(line("Lower line", std::move(po.lower), kWait, 1.4f)));
    o.lines.push_back(hide(line("Signal", std::move(po.signal), kGray)));
    static const char* kFam[] = {"Wedges", "Triangles", "Doubles", "Head and shoulders", "Flags"};
    for (int f = 0; f < patterns::kFamilies; ++f)
        o.lines.push_back(hide(line(kFam[f], std::move(po.family[static_cast<size_t>(f)]), kGray)));
    o.lines.push_back(hide(line("Pattern", std::move(po.kind), kGray)));
    return o;
}

// Andrews' pitchforks: the three swings joined (dashed), the median line and its two parallels as far
// as each fork was in force. The newest 40 are drawn, all but the last two faint.
Output pitchforkOutput(methods::Pitchfork pf) {
    Output o;
    const uint32_t kFork = rgba(90, 160, 255);
    o.pathColor = kFork;
    const size_t first = pf.forks.size() > 40 ? pf.forks.size() - 40 : 0;
    for (size_t q = first; q < pf.forks.size(); ++q) {
        const methods::Pitchfork::Fork& f = pf.forks[q];
        if (f.to <= f.bar[2]) continue;
        const bool faint = q + 2 < pf.forks.size();
        const uint32_t edge = withAlpha(f.price[2] < f.price[1] ? kGreen : kRed, faint ? 70 : 255);  // pointing up, down
        auto draw = [&](std::vector<size_t> bar, std::vector<double> price, uint32_t color, float width, bool dashed) {
            OutPath p;
            p.bar = std::move(bar);
            p.price = std::move(price);
            p.color = color;
            p.width = width;
            p.dashed = dashed;
            o.paths.push_back(std::move(p));
        };
        const double end = static_cast<double>(f.to);
        draw({f.bar[0], f.bar[1], f.bar[2]}, {f.price[0], f.price[1], f.price[2]}, withAlpha(edge, faint ? 50 : 150), 1.0f, true);
        const size_t mid = static_cast<size_t>(std::ceil(f.middleBar));
        draw({mid, f.to}, {f.median(static_cast<double>(mid)), f.median(end)}, withAlpha(kFork, faint ? 80 : 255), 1.6f, false);
        for (const int k : {1, 2})
            draw({f.bar[k], f.to}, {f.price[k], f.price[k] + f.slope * (end - static_cast<double>(f.bar[k]))}, edge, 1.2f, false);
    }
    o.lines.push_back(hidden("Median", std::move(pf.median)));
    o.lines.push_back(hidden("Upper", std::move(pf.upper)));
    o.lines.push_back(hidden("Lower", std::move(pf.lower)));
    o.lines.push_back(hidden("Hagopian", std::move(pf.hagopian.signal)));
    o.lines.push_back(hidden("Hagopian stop", std::move(pf.hagopian.stop)));
    o.lines.push_back(hidden("Hagopian target", std::move(pf.hagopian.target)));
    return o;
}

// Smart-money structure: the last swing high and low as steps, and a line from each broken swing to
// the bar that closed through it, named. The newest 250 breaks are drawn.
Output structureOutput(methods::Structure s) {
    Output o;
    o.lines.push_back(step("Swing high", std::move(s.high), withAlpha(kGreen, 130), 1.0f));
    o.lines.push_back(step("Swing low", std::move(s.low), withAlpha(kRed, 130), 1.0f));
    const size_t first = s.breaks.size() > 250 ? s.breaks.size() - 250 : 0;
    for (size_t q = first; q < s.breaks.size(); ++q) {
        const methods::Structure::Break& b = s.breaks[q];
        OutPath p;
        p.bar = {b.swing, b.bar};
        p.price = {b.price, b.price};
        p.color = b.up ? kGreen : kRed;
        p.width = b.choch ? 1.8f : 1.2f;
        p.dashed = !b.choch;
        p.text = b.choch ? "CHoCH" : "BOS";
        p.textAbove = b.up;
        o.paths.push_back(std::move(p));
    }
    o.lines.push_back(hidden("Change of character", std::move(s.choch.signal)));
    o.lines.push_back(hidden("Change of character stop", std::move(s.choch.stop)));
    o.lines.push_back(hidden("Break of structure", std::move(s.bos.signal)));
    o.lines.push_back(hidden("Break of structure stop", std::move(s.bos.stop)));
    o.lines.push_back(hidden("Structure", std::move(s.state)));
    return o;
}

// Turtle channels: the entry channel as steps, the exit channel thinner; the signals hidden.
Output turtleOutput(turtle::Out t, uint32_t col) {
    Output o;
    auto step = [](OutLine l) {
        l.draw = Draw::Step;
        return l;
    };
    auto hide = [](OutLine l) {
        l.hidden = true;
        return l;
    };
    o.lines.push_back(step(line("Entry high", std::move(t.entryHigh), kGreen, 1.4f)));
    o.lines.push_back(step(line("Entry low", std::move(t.entryLow), kRed, 1.4f)));
    o.lines.push_back(step(line("Exit high", std::move(t.exitHigh), withAlpha(col, 150), 1.0f)));
    o.lines.push_back(step(line("Exit low", std::move(t.exitLow), withAlpha(col, 150), 1.0f)));
    o.lines.push_back(hide(line("N", std::move(t.n), kGray)));
    o.lines.push_back(hide(line("System 1", std::move(t.breakout), kGray)));
    o.lines.push_back(hide(line("System 1 filtered", std::move(t.filtered), kGray)));
    o.lines.push_back(hide(line("Turtle Soup", std::move(t.soup), kGray)));
    o.lines.push_back(hide(line("Soup plus one", std::move(t.soupPlusOne), kGray)));
    o.lines.push_back(hide(line("Last breakout won", std::move(t.lastWon), kGray)));
    return o;
}

// Elliott counts: each count's swings joined and numbered (1-5, A-C), green for an impulse up,
// red for one down, named at its end; the signals and their stops and targets hidden.
Output elliottOutput(elliott::Out e) {
    Output o;
    auto hide = [](OutLine l) {
        l.hidden = true;
        return l;
    };
    o.pathColor = rgba(90, 160, 255);
    const size_t from = e.counts.size() > 150 ? e.counts.size() - 150 : 0;
    for (size_t k = from; k < e.counts.size(); ++k) {
        elliott::Count& ct = e.counts[k];
        OutPath pth;
        pth.bar = ct.bars;
        pth.price = ct.prices;
        pth.labels = std::move(ct.labels);
        pth.color = ct.dir > 0 ? kGreen : kRed;
        pth.width = 1.4f;
        pth.text = std::move(ct.text);
        const size_t m = pth.price.size();
        pth.textAbove = m < 2 || pth.price[m - 1] >= pth.price[m - 2];
        o.paths.push_back(std::move(pth));
    }
    static const char* kSet[] = {"Wave 3", "Wave 5", "Five waves done", "ABC done"};
    for (int k = 0; k < elliott::kSetups; ++k)
        o.lines.push_back(hide(line(kSet[k], std::move(e.signal[static_cast<size_t>(k)]), kGray)));
    o.lines.push_back(hide(line("Signal", std::move(e.any), kGray)));
    for (int k = 0; k < elliott::kSetups; ++k) {
        o.lines.push_back(hide(line(std::string(kSet[k]) + " stop", std::move(e.stop[static_cast<size_t>(k)]), kGray)));
        o.lines.push_back(hide(line(std::string(kSet[k]) + " target", std::move(e.target[static_cast<size_t>(k)]), kGray)));
    }
    o.lines.push_back(hide(line("Signal stop", std::move(e.anyStop), kGray)));
    o.lines.push_back(hide(line("Signal target", std::move(e.anyTarget), kGray)));
    return o;
}

// Fibonacci clusters and MTF levels: the nearest zone each side as shaded steps,
// and the signals for strategies.
Output levelsOutput(levels::Out lo, const std::vector<Candle>& c) {
    Output o;
    // Drawn only within 6 ATR of the close: a zone farther away cannot be reached in a bar or two
    // and would squash the candles. The signals and strength lines still see every zone.
    const Series a = atr(c, 14);
    for (size_t i = 0; i < c.size() && i < lo.supHi.size(); ++i) {
        const double far = std::isfinite(a[i]) ? 6.0 * a[i] : kNaN;
        if (!(c[i].c - lo.supHi[i] <= far)) lo.supHi[i] = lo.supLo[i] = kNaN;
        if (!(lo.resLo[i] - c[i].c <= far)) lo.resLo[i] = lo.resHi[i] = kNaN;
    }
    auto step = [](const char* name, Series v, uint32_t col, float w) {
        OutLine l = line(name, std::move(v), col, w);
        l.draw = Draw::Step;
        return l;
    };
    auto hide = [](OutLine l) { l.hidden = true; return l; };
    o.lines.push_back(step("Resistance top", std::move(lo.resHi), kRed, 1.4f));
    o.lines.push_back(step("Resistance bottom", std::move(lo.resLo), withAlpha(kRed, 150), 1.0f));
    o.lines.push_back(step("Support top", std::move(lo.supHi), withAlpha(kGreen, 150), 1.0f));
    o.lines.push_back(step("Support bottom", std::move(lo.supLo), kGreen, 1.4f));
    o.bands.push_back({0, 1, withAlpha(kRed, 40), withAlpha(kRed, 40)});
    o.bands.push_back({2, 3, withAlpha(kGreen, 40), withAlpha(kGreen, 40)});
    o.lines.push_back(hide(line("Bounce", std::move(lo.bounce), kGray)));
    o.lines.push_back(hide(line("Breakout", std::move(lo.breakout), kGray)));
    o.lines.push_back(hide(line("Support strength", std::move(lo.supStrength), kGray)));
    o.lines.push_back(hide(line("Resistance strength", std::move(lo.resStrength), kGray)));
    return o;
}

std::vector<IndicatorDef> buildRegistry() {
    std::vector<IndicatorDef> r;

    // ---- Overlays ----
    r.push_back({"sma", "Simple Moving Average", "Average close of the last N bars.", Pane::Overlay,
                 {{"Length", 20, 1, 1000, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("SMA", sma(closes(c), P(p, 0)), col));
                     return o;
                 }});
    r.push_back({"ema", "Exponential Moving Average", "Moving average that weights recent bars more.",
                 Pane::Overlay, {{"Length", 20, 1, 1000, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("EMA", ema(closes(c), P(p, 0)), col));
                     return o;
                 }});
    r.push_back({"wma", "Weighted Moving Average", "Linearly weighted moving average.", Pane::Overlay,
                 {{"Length", 20, 1, 1000, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("WMA", wma(closes(c), P(p, 0)), col));
                     return o;
                 }});
    r.push_back({"hma", "Hull Moving Average", "Fast, low-lag moving average.", Pane::Overlay,
                 {{"Length", 21, 2, 1000, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("HMA", hma(closes(c), P(p, 0)), col));
                     return o;
                 }});
    r.push_back({"vwap", "VWAP (daily)", "Volume-weighted average price, resets each UTC day.", Pane::Overlay, {},
                 [](const auto& c, const auto&, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("VWAP", vwap(c), col));
                     return o;
                 }});
    r.push_back({"bb", "Bollinger Bands", "SMA with bands k standard deviations away.", Pane::Overlay,
                 {{"Length", 20, 2, 500, true}, {"StdDev", 2.0, 0.1, 10, false}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     auto b = bollinger(closes(c), P(p, 0), p[1]);
                     Output o;
                     o.lines.push_back(line("Upper", b.upper, col, 1.0f));
                     o.lines.push_back(line("Basis", b.mid, kOrange, 1.0f));
                     o.lines.push_back(line("Lower", b.lower, col, 1.0f));
                     o.bands.push_back({0, 2, withAlpha(col, 22), withAlpha(col, 22)});
                     return o;
                 }});
    r.push_back({"kc", "Keltner Channels", "EMA with bands at a multiple of ATR.", Pane::Overlay,
                 {{"Length", 20, 1, 500, true}, {"ATR length", 10, 1, 500, true}, {"Multiplier", 2.0, 0.1, 10, false}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     auto b = keltner(c, P(p, 0), P(p, 1), p[2]);
                     Output o;
                     o.lines.push_back(line("Upper", b.upper, col, 1.0f));
                     o.lines.push_back(line("Basis", b.mid, kGray, 1.0f));
                     o.lines.push_back(line("Lower", b.lower, col, 1.0f));
                     o.bands.push_back({0, 2, withAlpha(col, 18), withAlpha(col, 18)});
                     return o;
                 }});
    r.push_back({"dc", "Donchian Channels", "Highest high and lowest low of the last N bars.", Pane::Overlay,
                 {{"Length", 20, 1, 500, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     auto b = donchian(c, P(p, 0));
                     Output o;
                     o.lines.push_back(line("Upper", b.upper, col, 1.0f));
                     o.lines.push_back(line("Basis", b.mid, kOrange, 1.0f));
                     o.lines.push_back(line("Lower", b.lower, col, 1.0f));
                     o.bands.push_back({0, 2, withAlpha(col, 16), withAlpha(col, 16)});
                     return o;
                 }});
    r.push_back({"supertrend", "Supertrend", "ATR trailing stop that flips with the trend.", Pane::Overlay,
                 {{"ATR length", 10, 1, 500, true}, {"Multiplier", 3.0, 0.1, 20, false}},
                 [](const auto& c, const auto& p, uint32_t) {
                     auto st = supertrend(c, P(p, 0), p[1]);
                     Output o;
                     o.lines.push_back(line("Up", st.up, kGreen, 2.0f));
                     o.lines.push_back(line("Down", st.down, kRed, 2.0f));
                     // +1 while the trend is up, -1 while down (for strategies).
                     Series dir(c.size(), kNaN);
                     for (size_t i = 0; i < c.size(); ++i)
                         if (st.dir[i] != 0) dir[i] = st.dir[i];
                     auto d = line("Dir", dir, kGray);
                     d.hidden = true;
                     o.lines.push_back(std::move(d));
                     return o;
                 }});
    r.push_back({"psar", "Parabolic SAR", "Stop-and-reverse dots that trail price.", Pane::Overlay,
                 {{"Start", 0.02, 0.001, 1, false}, {"Increment", 0.02, 0.001, 1, false}, {"Max", 0.2, 0.01, 1, false}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     Output o;
                     auto l = line("SAR", psar(c, p[0], p[1], p[2]), col);
                     l.draw = Draw::Dots;
                     o.lines.push_back(std::move(l));
                     return o;
                 }});
    r.push_back({"fibcluster", "Fibonacci clusters",
                 "Zones where Fibonacci levels of several swing legs agree: retracements (0.382, 0.5, 0.618, 0.786) "
                 "and extensions (1.272, 1.618) of the last legs between swings of 5, 13 and 34 bars each side. A zone "
                 "needs levels of Min legs different legs within Zone ATR x ATR(14). The nearest zone below the close "
                 "is support (green), above it resistance (red), drawn within 6 ATR of the close; a broken zone "
                 "changes role. Bounce is +1 when a rising bar dips into support and closes back above it (-1 the "
                 "mirror at resistance); Breakout is +1 when a rising bar closes above the whole resistance zone (-1 "
                 "below support). Measured on 661 Binance perpetuals, 2024-2026, after costs: on 4h bars the breakout "
                 "with the EMA 200 trend made +0.08R a trade, the same as with every level moved 1-3% off; on 1h bars "
                 "every version lost. The levels themselves added nothing.",
                 Pane::Overlay,
                 {{"Min legs", 4, 2, 8, true}, {"Zone ATR", 0.25, 0.05, 1.0, false}, {"Legs per size", 3, 1, 8, true}},
                 [](const auto& c, const auto& p, uint32_t) {
                     levels::FibParams fp;
                     fp.minHits = P(p, 0);
                     fp.zoneAtr = p[1];
                     fp.legs = P(p, 2);
                     return levelsOutput(levels::fibClusters(c, fp), c);
                 }});
    r.push_back({"mtfsr", "MTF support / resistance",
                 "Support and resistance from the two timeframes above the chart's (15m: 1h and 4h; 1h: 4h and 1D; 4h: "
                 "1D and 1W; 1D: 1W and 1 month), from closed candles only. Swing highs and lows there (2 candles each "
                 "side), the last Swings kept of each, weigh 1 on the nearer timeframe and 2 on the farther; levels "
                 "within Zone ATR x the nearer timeframe's ATR(14) form a zone, kept at Min weight (3: both timeframes "
                 "agree, or three swings of the nearer one). Support green, resistance red (within 6 ATR of the "
                 "close), Bounce and Breakout as in Fibonacci clusters. Measured on 661 Binance perpetuals, 2024-2026, "
                 "after costs: about nothing on 4h bars (+0.01 to +0.03R a trade), a loss on 1h, and no better than "
                 "the same rules on levels moved 1-3% off.",
                  Pane::Overlay,
                 {{"Min weight", 3, 1, 10, true}, {"Zone ATR", 0.25, 0.05, 1.0, false}, {"Swings kept", 8, 2, 30, true}},
                 [](const auto& c, const auto& p, uint32_t) {
                     levels::MtfParams mp;
                     mp.minStrength = P(p, 0);
                     mp.zoneAtr = p[1];
                     mp.pivots = P(p, 2);
                     return levelsOutput(levels::mtfLevels(c, mp), c);
                 }});
    r.push_back({"patterns", "Chart patterns",
                 "Wedges, triangles, double tops and bottoms, heads and shoulders and flags, found on swing highs and "
                 "lows of Swing bars each side and traded when a close breaks out of them. A pattern needs a height of "
                 "Min height x ATR(14); prices within Equal within x ATR count as equal; with Volume above 0 the "
                 "breakout bar must trade that many times its 20-bar average volume. Signal is +1 / -1 on a breakout "
                 "up / down from any pattern; Wedges, Triangles, Doubles, Head and shoulders and Flags give the same "
                 "for one family each. Upper and Lower line are the newest waiting pattern's lines. Measured on 661 "
                 "Binance perpetuals, 2024-2026, after costs, with the EMA 200 trend: on 4h bars wedges -0.07R a "
                 "trade, triangles and doubles +0.04R, heads and shoulders +0.11R, flags +0.01R, none reliably above "
                 "zero and all of it from shorts; on 1h bars about nothing. Wedges, doubles and heads and shoulders "
                 "beat the same trades at random nearby bars; triangles and flags did not.",
                 Pane::Overlay,
                 {{"Swing bars", 5, 2, 20, true},
                  {"Min height ATR", 2, 0.5, 10, false},
                  {"Equal within ATR", 0.5, 0.1, 2, false},
                  {"Volume x", 0, 0, 5, false}},
                 [](const auto& c, const auto& p, uint32_t) {
                     patterns::Params pp;
                     pp.swing = P(p, 0);
                     pp.minHeight = p[1];
                     pp.tol = p[2];
                     pp.volume = std::max(0.0, p[3]);
                     return patternsOutput(patterns::detect(c, pp));
                 }});
    r.push_back({"turtle", "Turtle channels",
                 "The Turtle traders' rules. System 1 buys a close above the highest high of the last Entry bars (20) "
                 "and sells a close below the lowest low; it leaves a long on a close below the lowest low of the last "
                 "Exit bars (10), a short above the highest high. System 1 filtered skips a breakout when the last one "
                 "(taken or not) would have won, then takes the Failsafe bars (55) breakout instead. System 2 is a "
                 "second copy with Entry 55 and Exit 20. N is the ATR of N bars (the stop was 2 N, a unit was added "
                 "every N / 2). Turtle Soup buys a new Entry-bar low that closes back above the old low (4+ bars old); "
                 "Soup plus one buys the bar after a new low closed below it, on a close back above it (mirrors sell). "
                 "Drawn: the entry channel (green / red) and the exit channel (thin). Measured on 661 Binance "
                 "perpetuals, 2024-2026, after costs, with the settings that did best in 2020-2023: System 1 -0.05R a "
                 "trade, filtered -0.03R, System 2 -0.17R (daily bars), 4 units added every N / 2 worse on every "
                 "timeframe, Turtle Soup -0.06R, Soup plus one +0.04R (4h); about what entries at random later bars "
                 "made, longs lost and shorts made all of it. No edge.",
                 Pane::Overlay,
                 {{"Entry bars", 20, 5, 300, true},
                  {"Exit bars", 10, 2, 200, true},
                  {"Failsafe bars", 55, 10, 400, true},
                  {"N bars", 20, 5, 100, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     turtle::Params tp;
                     tp.entry = P(p, 0);
                     tp.exit = P(p, 1);
                     tp.failsafe = P(p, 2);
                     tp.nBars = P(p, 3);
                     return turtleOutput(turtle::compute(c, tp), col);
                 }});
    r.push_back({"elliott", "Elliott waves",
                 "Elliott wave counts on swing highs and lows of Swing bars each side, kept to Elliott's rules (wave 2 "
                 "stays above the start, wave 3 is never the shortest, wave 4 stays out of wave 1). Wave 1 needs Min "
                 "wave x ATR(14); wave 2 retraces 38.2-78.6% of it; wave 4 at most 61.8% of wave 3. Signals (+1 / -1): "
                 "Wave 3, the close past the end of wave 1; Wave 5, the close that confirms wave 4; Five waves done, "
                 "after a whole impulse the close back past wave 4 (against it); ABC done, after an impulse and an A-B-C "
                 "correction the close past B (with it). Each has a stop and a target line on its signal bar. Measured "
                 "on 661 Binance perpetuals, 2024-2026, after costs, with the settings that did best in 2020-2023: "
                 "Wave 3 +0.06R a trade (4h), Wave 5 +0.19R (daily, 172 trades), Five waves done +0.18R (4h, 322 "
                 "trades), ABC done -0.12R (1h), any setup +0.07R (daily); none reliably above zero, longs lost and "
                 "shorts made all of it.",
                 Pane::Overlay,
                 {{"Swing bars", 5, 2, 30, true}, {"Min wave ATR", 2, 0.5, 10, false}},
                 [](const auto& c, const auto& p, uint32_t) {
                     elliott::Params ep;
                     ep.swing = P(p, 0);
                     ep.minWave = p[1];
                     return elliottOutput(elliott::detect(c, ep));
                 }});
    r.push_back({"proof", "Proof chart",
                 "Fair value and noise band, with signals graded by their own walk-forward record. "
                 "Signal is +1 / -1 on bars with a strong long / short signal.",
                 Pane::Overlay, {{"Fair length", 20, 5, 200, true}, {"Evidence", 2.0, 0.5, 6, false}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     proof::Settings s;
                     s.fairLength = P(p, 0);
                     s.strongT = p[1];
                     proof::Output pr = proof::compute(c, s);
                     Output o;
                     o.lines.push_back(line("Fair", pr.fair, col, 1.8f));
                     o.lines.push_back(line("Upper", pr.bandHi, withAlpha(col, 110), 1.0f));
                     o.lines.push_back(line("Lower", pr.bandLo, withAlpha(col, 110), 1.0f));
                     o.bands.push_back({1, 2, withAlpha(col, 20), withAlpha(col, 20)});
                     Series state(c.size()), clarity(c.size());
                     for (size_t i = 0; i < c.size(); ++i) {
                         state[i] = pr.state[i];
                         clarity[i] = pr.strength[i];
                     }
                     auto hide = [](OutLine l) { l.hidden = true; return l; };
                     o.lines.push_back(hide(line("Signal", proof::strongSignalSeries(pr, c.size()), kGray)));
                     o.lines.push_back(hide(line("State", std::move(state), kGray)));
                     o.lines.push_back(hide(line("Clarity", std::move(clarity), kGray)));
                     return o;
                 }});
    r.push_back({"ichimoku", "Ichimoku Cloud",
                 "Conversion/base lines, leading spans (cloud) and lagging span. TK cross is +1 when Conversion "
                 "crosses above Base while the close is above the cloud, -1 when it crosses below while the close is "
                 "below the cloud. Measured on the 20 most traded Binance perpetuals after costs, left on the reverse "
                 "cross: on 4h bars +0.14R a trade in 2020-2023 and +0.11R in 2024-2026, on daily bars +0.10R and "
                 "+0.14R, on 1h bars about nothing. The steadiest trade rule of the twelve-methods study.",
                 Pane::Overlay,
                 {{"Conversion", 9, 1, 200, true}, {"Base", 26, 1, 200, true}, {"Span B", 52, 1, 400, true},
                  {"Displacement", 26, 1, 200, true}},
                 [](const auto& c, const auto& p, uint32_t) {
                     auto ic = ichimoku(c, P(p, 0), P(p, 1), P(p, 2));
                     int disp = P(p, 3);
                     Output o;
                     o.lines.push_back(line("Conversion", ic.tenkan, rgba(41, 98, 255), 1.0f));
                     o.lines.push_back(line("Base", ic.kijun, rgba(183, 28, 28), 1.0f));
                     auto a = line("Span A", ic.spanA, rgba(67, 160, 71), 1.0f);
                     a.shift = disp - 1;
                     auto b = line("Span B", ic.spanB, rgba(244, 67, 54), 1.0f);
                     b.shift = disp - 1;
                     auto lag = line("Lagging", ic.chikou, rgba(67, 160, 71), 1.0f);
                     lag.shift = -(disp - 1);
                     o.lines.push_back(std::move(a));
                     o.lines.push_back(std::move(b));
                     o.lines.push_back(std::move(lag));
                     o.bands.push_back({2, 3, rgba(67, 160, 71, 40), rgba(244, 67, 54, 40)});
                     methods::Rule tk = methods::tkCross(c, P(p, 0), P(p, 1), P(p, 2), disp - 1);
                     o.lines.push_back(hidden("TK cross", std::move(tk.signal)));
                     o.lines.push_back(hidden("TK cross stop", std::move(tk.stop)));
                     return o;
                 }});
    r.push_back({"profile", "Market profile",
                 "Where the last session's volume traded: the point of control is the price with the most of it, the "
                 "value area the 70% around that. Session: 0 picks it from the bars (under 1h a day, 1h and longer a "
                 "week, daily bars a month), 1 a day, 2 a week, 3 a month; days in UTC, weeks from Monday. Acceptance "
                 "is +1 when a session that opened below the value area's high has two closes in a row above it (-1 "
                 "the mirror below its low), once a session. Measured on the 20 most traded Binance perpetuals, "
                 "2024-2026, after costs, with the EMA 200 trend, a stop at the point of control and a 2R target: "
                 "+0.14R a trade on 1h bars (1565 trades), +0.10R on 4h (981); about as much in 2020-2023.",
                 Pane::Overlay, {{"Session", 0, 0, 3, true}},
                 [](const auto& c, const auto& p, uint32_t) {
                     methods::Profile mp = methods::marketProfile(c, static_cast<methods::Session>(static_cast<int>(std::lround(p[0]))));
                     Output o;
                     o.lines.push_back(step("Value area high", std::move(mp.high), kGreen, 1.2f));
                     o.lines.push_back(step("Point of control", std::move(mp.poc), kOrange, 1.6f));
                     o.lines.push_back(step("Value area low", std::move(mp.low), kRed, 1.2f));
                     o.bands.push_back({0, 2, withAlpha(kOrange, 18), withAlpha(kOrange, 18)});
                     o.lines.push_back(hidden("Acceptance", std::move(mp.acceptance.signal)));
                     o.lines.push_back(hidden("Acceptance stop", std::move(mp.acceptance.stop)));
                     o.lines.push_back(hidden("Acceptance target", std::move(mp.acceptance.target)));
                     return o;
                 }});
    r.push_back({"hilo", "Gann HiLo activator",
                 "Gann's trend line: up once a close is above the average high of the last Length bars, down once a "
                 "close is below their average low. While up the line is the average low, while down the average high. "
                 "State is +1 up, -1 down. Measured on the 20 most traded Binance perpetuals, 2024-2026, after costs, "
                 "trading each turn that closes on its side of the Ichimoku cloud (9/26/52) until it turns back: +0.11R "
                 "a trade on 4h bars (2348 trades; +0.17R in 2020-2023), +0.16R on daily (316 trades; +0.13R), nothing "
                 "on 1h. The Auto Trader trades this rule on 4h bars by default.",
                 Pane::Overlay, {{"Length", 20, 2, 200, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     methods::HiLo hl = methods::hilo(c, P(p, 0));
                     Output o;
                     o.lines.push_back(step("HiLo", std::move(hl.line), col, 1.6f));
                     o.lines.push_back(hidden("State", std::move(hl.state)));
                     return o;
                 }});
    r.push_back({"vsa", "Volume spread analysis",
                 "Effort (volume) against result (range). Pressure is where bars closed in their range, weighted by "
                 "volume, averaged over Pressure bars: 1 all buying, -1 all selling. Effort with result is +1 on a bar "
                 "with Volume x the average volume and at least 1.3 ATR(14) that closes near its high and above the "
                 "last 20 bars (-1 the mirror). Measured on the 20 most traded Binance perpetuals, 2024-2026, after "
                 "costs, left when Pressure turns: on daily bars +0.19R a trade (289 trades; +0.23R in 2020-2023), "
                 "+0.03R on 4h, -0.05R on 1h; over all coins it lost on daily bars too.",
                 Pane::Separate, {{"Volume x", 1.5, 1, 10, false}, {"Pressure bars", 10, 2, 200, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     methods::Effort e = methods::effort(c, p[0], P(p, 1));
                     Output o;
                     o.lines.push_back(line("Pressure", std::move(e.pressure), col, 1.6f));
                     o.lines.push_back(hidden("Effort with result", std::move(e.effort.signal)));
                     o.lines.push_back(hidden("Effort with result stop", std::move(e.effort.stop)));
                     o.levels = {0};
                     return o;
                 }});
    r.push_back({"pnf", "Point and figure",
                 "Columns of X (rising) and O (falling) on closes: a column grows box by box and turns after three "
                 "boxes the other way. The box is Box ATR x the average ATR(14), as a share of the price. Drawn: the "
                 "current column's top and bottom. Double top is +1 when a column of X passes the last one, -1 when a "
                 "column of O falls below the last one (a double bottom); Triple top the same when the last two "
                 "columns had ended level. Measured on the 20 most traded Binance perpetuals, 2024-2026, after costs, "
                 "with the EMA 200 trend, left on the opposite double top, as an average over 16 positions of the "
                 "boxes: triple tops on 4h bars +0.12R a trade (325 trades; +0.21R in 2020-2023), on 1h +0.03R; "
                 "double tops +0.07R on 4h and +0.05R on 1h.",
                 Pane::Overlay, {{"Box ATR", 0.5, 0.1, 5, false}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     methods::PointFigure pf = methods::pointFigure(c, p[0]);
                     Output o;
                     o.lines.push_back(step("Column top", std::move(pf.top), kGreen, 1.2f));
                     o.lines.push_back(step("Column bottom", std::move(pf.bottom), kRed, 1.2f));
                     o.bands.push_back({0, 1, withAlpha(col, 26), withAlpha(col, 26)});
                     o.lines.push_back(hidden("Double top", std::move(pf.doubleTop.signal)));
                     o.lines.push_back(hidden("Double top stop", std::move(pf.doubleTop.stop)));
                     o.lines.push_back(hidden("Last signal", std::move(pf.state)));
                     o.lines.push_back(hidden("Triple top", std::move(pf.tripleTop.signal)));
                     o.lines.push_back(hidden("Triple top stop", std::move(pf.tripleTop.stop)));
                     return o;
                 }});
    r.push_back({"bricks", "Renko breakout",
                 "Renko bricks on closes, each Box ATR x the average ATR(14) as a share of the price; a turn needs two "
                 "bricks. Drawn: the highest and lowest of the last 20 bricks. Breakout is +1 when the bricks pass "
                 "that high, -1 when they pass that low. Measured on the 20 most traded Binance perpetuals, "
                 "2024-2026, after costs, with the EMA 200 trend and a 3R target, as an average over 16 positions of "
                 "the bricks: +0.15R a trade on 4h bars (166 trades; +0.26R in 2020-2023) and +0.14R on 1h (649; "
                 "+0.06R), a loss on daily bars. Few trades, so the numbers are rough: on 4h the 16 positions gave "
                 "+0.02R to +0.26R, and the one used here the +0.02R (on 1h, +0.21R).",
                 Pane::Overlay, {{"Box ATR", 1.0, 0.1, 5, false}},
                 [](const auto& c, const auto& p, uint32_t) {
                     methods::Bricks b = methods::bricks(c, p[0]);
                     Output o;
                     o.lines.push_back(step("High of 20 bricks", std::move(b.high), kGreen, 1.2f));
                     o.lines.push_back(step("Low of 20 bricks", std::move(b.low), kRed, 1.2f));
                     o.lines.push_back(hidden("Breakout", std::move(b.breakout.signal)));
                     o.lines.push_back(hidden("Breakout stop", std::move(b.breakout.stop)));
                     o.lines.push_back(hidden("Trend", std::move(b.state)));
                     return o;
                 }});
    r.push_back({"pitchfork", "Andrews' pitchfork",
                 "A median line from one swing through the middle of the next two, with a parallel through each of "
                 "them. Swings have Swing bars on each side; with Schiff 1 the median starts from the middle of the "
                 "first leg instead of its beginning. Hagopian is +1 when, in a fork pointing down, the price closes "
                 "above the upper parallel without ever having reached the median line (-1 the mirror). Measured on "
                 "the 20 most traded Binance perpetuals, 2024-2026, after costs, with the EMA 200 trend: +0.10R a "
                 "trade on 4h bars (+0.11R in 2020-2023), but a loss on 1h and daily bars and over all coins.",
                 Pane::Overlay, {{"Swing bars", 12, 2, 50, true}, {"Schiff", 1, 0, 1, true}},
                 [](const auto& c, const auto& p, uint32_t) {
                     return pitchforkOutput(methods::pitchfork(c, P(p, 0), p[1] > 0.5));
                 }});
    r.push_back({"structure", "Smart-money structure",
                 "Market structure as smart-money traders read it, on swing highs and lows of Swing bars each side. A "
                 "close through the last swing with the structure is a break of structure (BOS); against it, a change "
                 "of character (CHoCH). Both are drawn from the swing to the bar that broke it, and are +1 up, -1 "
                 "down. Measured on the 20 most traded Binance perpetuals, 2024-2026, after costs, with the EMA 200 "
                 "trend: buying a change of character and leaving on a break back made +0.05R a trade on 1h bars and "
                 "+0.08R on 4h (+0.09R and +0.07R in 2020-2023). Order blocks, fair value gaps and liquidity "
                 "sweeps, tested on 2020-2023, lost on both.",
                 Pane::Overlay, {{"Swing bars", 10, 2, 50, true}},
                 [](const auto& c, const auto& p, uint32_t) { return structureOutput(methods::structure(c, P(p, 0))); }});

    // ---- Separate panes ----
    r.push_back({"volume", "Volume", "Traded volume per bar with a moving average.", Pane::Separate,
                 {{"MA length", 20, 1, 500, true}},
                 [](const auto& c, const auto& p, uint32_t) {
                     Output o;
                     auto v = line("Volume", volumes(c), kGreen);
                     v.draw = Draw::Histogram;
                     v.sign.resize(c.size());
                     for (size_t i = 0; i < c.size(); ++i) v.sign[i] = c[i].c >= c[i].o ? 1 : -1;
                     o.lines.push_back(std::move(v));
                     o.lines.push_back(line("MA", sma(volumes(c), P(p, 0)), kOrange, 1.2f));
                     return o;
                 }});
    r.push_back({"tide", "Tide strength",
                 "How much the trend agrees across time scales from 4 to 128 bars, each measured against noise "
                 "(-1 down everywhere, +1 up everywhere). Turn is +1 / -1 where the tide turns up / down; Signal "
                 "only on turns whose direction already had a clear walk-forward record.",
                 Pane::Separate, {{"Hold", 10, 1, 200, true}, {"Evidence", 2.0, 0.5, 6, false}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     tide::Settings s;
                     s.hold = P(p, 0);
                     s.strongT = p[1];
                     tide::Output td = tide::compute(c, s);
                     Output o;
                     o.lines.push_back(line("Strength", td.strength, col, 1.6f));
                     auto hide = [](OutLine l) { l.hidden = true; return l; };
                     o.lines.push_back(hide(line("Turn", tide::turnSeries(td, c.size(), false), kGray)));
                     o.lines.push_back(hide(line("Signal", tide::turnSeries(td, c.size(), true), kGray)));
                     o.levels = {-0.6, 0, 0.6};
                     o.fixedMin = -1;
                     o.fixedMax = 1;
                     return o;
                 }});
    r.push_back({"compass", "Compass reading",
                 "The trend over the last 4, 7, 14 and 30 days in noise units, averaged. A LONG call starts above "
                 "+0.5 and ends below 0, a SHORT call the mirror way, and a side only calls while its own paper record "
                 "on these bars pays (LONG on and SHORT off until 5 finished calls say otherwise). Call is +1 while "
                 "LONG, -1 while SHORT, 0 while NEUTRAL.",
                 Pane::Separate, {},
                 [](const auto& c, const auto&, uint32_t col) {
                     compass::Output co = compass::compute(c);
                     Output o;
                     Series reading(co.reading.begin(), co.reading.end());
                     o.lines.push_back(line("Reading", reading, col, 1.6f));
                     auto hidden = line("Call", compass::callSeries(co), kGray);
                     hidden.hidden = true;
                     o.lines.push_back(std::move(hidden));
                     o.levels = {-0.5, 0, 0.5};
                     o.fixedMin = -2.5;
                     o.fixedMax = 2.5;
                     return o;
                 }});
    r.push_back({"odds", "Odds chances",
                 "The chance (%) that a LONG or a SHORT call made at this bar's close comes true: price touches a target "
                 "0.6 typical day moves away on 1h bars and longer (0.3 on shorter ones) before a stop 0.75 day moves the "
                 "other way. A side calls above its line "
                 "(the most likely tenth of 2020-2023), only while its own paper record on these bars allows it (SHORT on "
                 "and LONG off until 30 answered calls say otherwise), one call at a time, and none for 48 hours after a "
                 "call that lost. Call is +1 or -1 at the bar a call is made, 0 elsewhere.",
                 Pane::Separate, {},
                 [](const auto& c, const auto&, uint32_t col) {
                     odds::Output oo = odds::compute(c);
                     Output o;
                     Series lo(oo.chanceLong.size()), sh(oo.chanceShort.size());
                     for (size_t i = 0; i < lo.size(); ++i) {
                         lo[i] = std::isfinite(oo.chanceLong[i]) ? oo.chanceLong[i] * 100.0 : kNaN;
                         sh[i] = std::isfinite(oo.chanceShort[i]) ? oo.chanceShort[i] * 100.0 : kNaN;
                     }
                     o.lines.push_back(line("LONG chance", lo, col, 1.4f));
                     o.lines.push_back(line("SHORT chance", sh, rgba(235, 95, 95), 1.4f));
                     auto hidden = line("Call", odds::callSeries(oo), kGray);
                     hidden.hidden = true;
                     o.lines.push_back(std::move(hidden));
                     o.levels = {oo.callLong * 100, oo.callShort * 100};
                     o.fixedMin = 50;
                     o.fixedMax = 100;
                     return o;
                 }});
    r.push_back({"forecast", "Forecast",
                 "The Forecast chart's 4-bar forecast in noise units: 58 readings (every indicator here, market structure "
                 "and Wyckoff phases) weighted by one set of weights fitted on 2020-2023 and judged on 2024-2026, where it "
                 "called the direction right 50.5-52% of the time (1h to 1D), close to a coin toss. Call is +1 or -1 at a "
                 "close where the forecast is strong (beyond +-0.16, the top fiftieth of 2020-2023), 0 elsewhere.",
                 Pane::Separate, {},
                 [](const auto& c, const auto&, uint32_t col) {
                     forecast::Output fo = forecast::compute(c);
                     Output o;
                     Series z(fo.z4.begin(), fo.z4.end());
                     o.lines.push_back(line("Forecast", z, col, 1.4f));
                     auto hidden = line("Call", forecast::callSeries(fo), kGray);
                     hidden.hidden = true;
                     o.lines.push_back(std::move(hidden));
                     o.levels = {-0.16, 0, 0.16};
                     o.fixedMin = -0.5;
                     o.fixedMax = 0.5;
                     return o;
                 }});
    r.push_back({"gainers", "Gainer odds",
                 "The Gainers radar on 1h bars (shorter bars are read as whole hours; longer ones show nothing): the chance "
                 "(%) of +10% or more within the next 24 hours (green) and of -10% or worse (red), from the pattern that came "
                 "before the day's top gainers on every USDT perpetual since 2020: volume waking up against its own normal, "
                 "swings growing, a busy and younger market. Any market's chance is about 4.6%. Fitted on 2020-2023 and on "
                 "2024-2026 its chances held (said 10-20%, came 12%), but the red line rises with the green: it finds big "
                 "movers, not their direction. Setup is 1 where the green line is at or above Buy at (the Gainers trader's "
                 "line), 0 elsewhere.",
                 Pane::Separate, {{"Buy at %", 15, 5, 40, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     gainers::Series gs = gainers::series(c);
                     const double at = P(p, 0);
                     Output o;
                     Series up(gs.up.size()), dn(gs.down.size()), setup(gs.up.size());
                     for (size_t i = 0; i < up.size(); ++i) {
                         up[i] = std::isfinite(gs.up[i]) ? gs.up[i] * 100.0 : kNaN;
                         dn[i] = std::isfinite(gs.down[i]) ? gs.down[i] * 100.0 : kNaN;
                         setup[i] = std::isfinite(up[i]) ? (up[i] >= at ? 1.0 : 0.0) : kNaN;
                     }
                     o.lines.push_back(line("+10% chance", up, col, 1.5f));
                     o.lines.push_back(line("-10% chance", dn, rgba(235, 95, 95), 1.2f));
                     auto hidden = line("Setup", setup, kGray);
                     hidden.hidden = true;
                     o.lines.push_back(std::move(hidden));
                     o.levels = {gainers::kBaseChance * 100.0, at};
                     o.fixedMin = 0;
                     o.fixedMax = 40;
                     return o;
                 }});
    r.push_back({"rsi", "Relative Strength Index", "Momentum oscillator 0-100; >70 overbought, <30 oversold.",
                 Pane::Separate, {{"Length", 14, 2, 500, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("RSI", rsi(closes(c), P(p, 0)), col));
                     o.levels = {30, 50, 70};
                     o.fixedMin = 0;
                     o.fixedMax = 100;
                     return o;
                 }});
    r.push_back({"macd", "MACD", "Difference of two EMAs, its signal line and histogram.", Pane::Separate,
                 {{"Fast", 12, 1, 500, true}, {"Slow", 26, 1, 500, true}, {"Signal", 9, 1, 500, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     auto m = macd(closes(c), P(p, 0), P(p, 1), P(p, 2));
                     Output o;
                     auto h = line("Hist", m.hist, kGreen);
                     h.draw = Draw::Histogram;
                     o.lines.push_back(std::move(h));
                     o.lines.push_back(line("MACD", m.macd, col));
                     o.lines.push_back(line("Signal", m.signal, kOrange));
                     o.levels = {0};
                     return o;
                 }});
    r.push_back({"stoch", "Stochastic", "Where the close sits in the recent high-low range.", Pane::Separate,
                 {{"%K length", 14, 1, 500, true}, {"%K smoothing", 3, 1, 50, true}, {"%D length", 3, 1, 50, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     auto s = stochastic(c, P(p, 0), P(p, 1), P(p, 2));
                     Output o;
                     o.lines.push_back(line("%K", s.k, col));
                     o.lines.push_back(line("%D", s.d, kOrange));
                     o.levels = {20, 80};
                     o.fixedMin = 0;
                     o.fixedMax = 100;
                     return o;
                 }});
    r.push_back({"stochrsi", "Stochastic RSI", "Stochastic applied to RSI values.", Pane::Separate,
                 {{"RSI length", 14, 2, 500, true}, {"Stoch length", 14, 1, 500, true}, {"K", 3, 1, 50, true},
                  {"D", 3, 1, 50, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     auto s = stochRsi(closes(c), P(p, 0), P(p, 1), P(p, 2), P(p, 3));
                     Output o;
                     o.lines.push_back(line("K", s.k, col));
                     o.lines.push_back(line("D", s.d, kOrange));
                     o.levels = {20, 80};
                     o.fixedMin = 0;
                     o.fixedMax = 100;
                     return o;
                 }});
    r.push_back({"atr", "Average True Range", "Average bar range including gaps (volatility).", Pane::Separate,
                 {{"Length", 14, 1, 500, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("ATR", atr(c, P(p, 0)), col));
                     return o;
                 }});
    r.push_back({"adx", "ADX / DMI", "Trend strength (ADX) with directional lines +DI / -DI.", Pane::Separate,
                 {{"Length", 14, 2, 500, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     auto a = adx(c, P(p, 0));
                     Output o;
                     o.lines.push_back(line("ADX", a.adx, col, 2.0f));
                     o.lines.push_back(line("+DI", a.plusDi, kGreen, 1.0f));
                     o.lines.push_back(line("-DI", a.minusDi, kRed, 1.0f));
                     o.levels = {20, 25};
                     return o;
                 }});
    r.push_back({"cci", "Commodity Channel Index", "Distance of price from its average in mean deviations.",
                 Pane::Separate, {{"Length", 20, 2, 500, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("CCI", cci(c, P(p, 0)), col));
                     o.levels = {-100, 0, 100};
                     return o;
                 }});
    r.push_back({"obv", "On-Balance Volume", "Running total of volume signed by close direction.", Pane::Separate, {},
                 [](const auto& c, const auto&, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("OBV", obv(c), col));
                     return o;
                 }});
    r.push_back({"mfi", "Money Flow Index", "Volume-weighted RSI, 0-100.", Pane::Separate,
                 {{"Length", 14, 2, 500, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("MFI", mfi(c, P(p, 0)), col));
                     o.levels = {20, 80};
                     o.fixedMin = 0;
                     o.fixedMax = 100;
                     return o;
                 }});
    r.push_back({"willr", "Williams %R", "Close relative to the recent range, -100 to 0.", Pane::Separate,
                 {{"Length", 14, 1, 500, true}},
                 [](const auto& c, const auto& p, uint32_t col) {
                     Output o;
                     o.lines.push_back(line("%R", williamsR(c, P(p, 0)), col));
                     o.levels = {-80, -20};
                     o.fixedMin = -100;
                     o.fixedMax = 0;
                     return o;
                 }});
    return r;
}

}  // namespace

const std::vector<IndicatorDef>& registry() {
    static const std::vector<IndicatorDef> r = buildRegistry();
    return r;
}

const IndicatorDef* find(std::string_view id) {
    for (const auto& d : registry())
        if (id == d.id) return &d;
    return nullptr;
}

Instance makeInstance(const IndicatorDef& def, int uid, uint32_t color) {
    Instance in;
    in.uid = uid;
    in.id = def.id;
    in.color = color;
    for (const auto& p : def.params) in.params.push_back(p.def);
    return in;
}

std::string label(const Instance& inst) {
    const IndicatorDef* def = find(inst.id);
    if (!def) return inst.id;
    std::string s = def->name;
    // Short names for the common ones read better on the chart.
    static const std::pair<const char*, const char*> shortNames[] = {
        {"sma", "SMA"}, {"ema", "EMA"}, {"wma", "WMA"}, {"hma", "HMA"}, {"bb", "BB"}, {"kc", "KC"},
        {"dc", "DC"}, {"rsi", "RSI"}, {"stoch", "Stoch"}, {"stochrsi", "StochRSI"}, {"atr", "ATR"},
        {"adx", "ADX"}, {"cci", "CCI"}, {"obv", "OBV"}, {"mfi", "MFI"}, {"willr", "%R"},
        {"psar", "SAR"}, {"vwap", "VWAP"}, {"ichimoku", "Ichimoku"}, {"supertrend", "Supertrend"},
        {"macd", "MACD"}, {"volume", "Vol"}, {"proof", "Proof"}, {"tide", "Tide"}, {"compass", "Compass"},
        {"odds", "Odds"}, {"gainers", "Gainers"}, {"forecast", "Forecast"}, {"fibcluster", "Fib clusters"},
        {"mtfsr", "MTF S/R"}, {"patterns", "Patterns"}, {"turtle", "Turtle"}, {"elliott", "Elliott"},
        {"profile", "Profile"}, {"hilo", "HiLo"}, {"vsa", "VSA"}, {"pnf", "P&F"}, {"bricks", "Renko"},
        {"pitchfork", "Pitchfork"}, {"structure", "SMC"},
    };
    for (const auto& [id, name] : shortNames)
        if (inst.id == id) s = name;
    for (size_t i = 0; i < inst.params.size() && i < def->params.size(); ++i) {
        s += i == 0 ? " " : ", ";
        if (def->params[i].integer) {
            s += std::to_string(static_cast<long>(std::lround(inst.params[i])));
            continue;
        }
        // 2, 0.5, 0.25, 0.015: no trailing zeros.
        std::string v = fmt(inst.params[i], std::fabs(inst.params[i]) < 0.1 ? 3 : 2);
        if (v.find('.') != std::string::npos) {
            while (v.back() == '0') v.pop_back();
            if (v.back() == '.') v.pop_back();
        }
        s += v == "-0" ? "0" : v;
    }
    return s;
}

}  // namespace cw::ind
