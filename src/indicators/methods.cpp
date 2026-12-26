#include "indicators/methods.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "indicators/indicators.hpp"
#include "indicators/levels.hpp"

namespace cw::methods {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

// The bars as one side sees them: shorts read negated prices with high and low swapped, so the long
// rule finds them too.
struct Side {
    Series o, h, l, c;
};

Side sideOf(const std::vector<Candle>& k, bool mirrored) {
    Side s;
    for (Series* v : {&s.o, &s.h, &s.l, &s.c}) v->reserve(k.size());
    for (const Candle& b : k) {
        s.o.push_back(mirrored ? -b.o : b.o);
        s.h.push_back(mirrored ? -b.l : b.h);
        s.l.push_back(mirrored ? -b.h : b.l);
        s.c.push_back(mirrored ? -b.c : b.c);
    }
    return s;
}

// One side's signals, in that side's prices.
struct Fires {
    std::vector<char> on;
    Series stop, target;
    explicit Fires(size_t n) : on(n, 0), stop(n, kNaN), target(n, kNaN) {}
    void at(size_t i, double st, double tg) {
        on[i] = 1;
        stop[i] = st;
        target[i] = tg;
    }
};

Rule combine(const Fires& up, const Fires& down, const std::vector<Candle>& k, const Series& atr, bool logPrices = false) {
    const size_t n = k.size();
    Rule r;
    r.signal.assign(n, 0.0);
    r.stop.assign(n, kNaN);
    r.target.assign(n, kNaN);
    for (size_t i = 0; i < n; ++i) {
        const int d = up.on[i] - down.on[i];
        if (d == 0 || !std::isfinite(atr[i])) continue;
        auto price = [&](double v) {
            v *= d;
            return logPrices ? std::exp(v) : v;
        };
        const Fires& f = d > 0 ? up : down;
        double stop = price(f.stop[i]);
        if (!(d * (k[i].c - stop) >= atr[i])) stop = k[i].c - d * atr[i];
        r.signal[i] = d;
        r.stop[i] = stop;
        r.target[i] = price(f.target[i]);
    }
    return r;
}

Series atr14(const std::vector<Candle>& k) {
    const Side s = sideOf(k, false);
    return levels::wilderAtr(s.h, s.l, s.c, 14);
}

// Box size for point and figure and Renko, in log price: the average ATR(14) / close of the 100 bars
// before each bar (at least 20 of them) x `box`.
Series boxes(const std::vector<Candle>& k, const Series& atr, double box) {
    Series out(k.size(), kNaN);
    double sum = 0;
    size_t have = 0;
    auto value = [&](size_t i) { return atr[i] / k[i].c; };
    for (size_t i = 0; i < k.size(); ++i) {
        if (have >= 20) out[i] = sum / static_cast<double>(have) * box;
        if (std::isfinite(atr[i]) && k[i].c > 0) {
            sum += value(i);
            ++have;
            if (have > 100) {
                sum -= value(i - 100);
                --have;
            }
        }
    }
    return out;
}

// Boxes and bricks end on multiples of their size, so that where the history starts does not matter
// for long: two histories agree from the first turn they share.
double gridBelow(double x, double b) { return std::floor(x / b + 1e-9) * b; }
double gridAbove(double x, double b) { return std::ceil(x / b - 1e-9) * b; }

Series logCloses(const std::vector<Candle>& k, int dir) {
    Series x;
    x.reserve(k.size());
    for (const Candle& b : k) x.push_back(dir * std::log(b.c));
    return x;
}

const levels::Swing* lastSwing(const levels::ZigZag& z, bool high) {
    for (size_t q = z.list.size(); q-- > 0;)
        if (z.list[q].high == high) return &z.list[q];
    return nullptr;
}

// ---- Market profile ----------------------------------------------------------------

struct Area {
    double high = kNaN, poc = kNaN, low = kNaN;
};

Area valueArea(const std::vector<Candle>& k, size_t from, size_t end) {
    constexpr int kBins = 60;
    constexpr double kShare = 0.70;
    double hi = -kInf, lo = kInf, total = 0;
    for (size_t i = from; i < end; ++i) {
        hi = std::max(hi, k[i].h);
        lo = std::min(lo, k[i].l);
        total += ind::candleVolume(k[i]);
    }
    Area a;
    if (!(hi > lo) || !(total > 0)) return a;
    const double w = (hi - lo) / kBins;
    double bin[kBins] = {};
    for (size_t i = from; i < end; ++i) {
        const double v = ind::candleVolume(k[i]);
        if (!(v > 0)) continue;
        const double x = (k[i].l - lo) / w, y = (k[i].h - lo) / w;
        const int i0 = std::min(kBins - 1, static_cast<int>(x)), i1 = std::min(kBins - 1, static_cast<int>(y));
        if (i0 == i1 || y - x <= 0) {
            bin[i0] += v;
            continue;
        }
        for (int t = i0; t <= i1; ++t) {
            const double part = std::min(y, t + 1.0) - std::max(x, static_cast<double>(t));
            if (part > 0) bin[t] += v * part / (y - x);
        }
    }
    int poc = 0;
    for (int t = 1; t < kBins; ++t)
        if (bin[t] > bin[poc]) poc = t;
    int up = poc, dn = poc;
    double inside = bin[poc];
    while (inside < kShare * total && (dn > 0 || up < kBins - 1)) {
        const double above = up < kBins - 1 ? bin[up + 1] : -1, below = dn > 0 ? bin[dn - 1] : -1;
        if (above >= below) inside += bin[++up];
        else inside += bin[--dn];
    }
    a.poc = lo + (poc + 0.5) * w;
    a.high = lo + (up + 1) * w;
    a.low = lo + dn * w;
    return a;
}

long sessionOf(double t, Session s) {
    const long day = static_cast<long>(std::floor(t / 86400.0));
    if (s == Session::Day) return day;
    if (s == Session::Week) return (day + 3) / 7;  // 1970-01-01 was a Thursday
    // The calendar month of a day count (Howard Hinnant's civil_from_days).
    const long z = day + 719468, era = z / 146097, doe = z - era * 146097;
    const long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long mp = (5 * (doe - (365 * yoe + yoe / 4 - yoe / 100)) + 2) / 153;  // March = 0
    return (yoe + era * 400) * 12 + mp;
}

}  // namespace

// ---- Ichimoku -----------------------------------------------------------------------

Rule tkCross(const std::vector<Candle>& k, int conversion, int base, int spanB, int ahead) {
    const size_t n = k.size(), back = static_cast<size_t>(std::max(0, ahead));
    const ind::IchimokuOut ic = ind::ichimoku(k, conversion, base, spanB);
    const Series atr = atr14(k);
    Fires up(n), down(n);
    for (size_t i = back + 1; i < n; ++i) {
        const double a = ic.spanA[i - back], b = ic.spanB[i - back], base1 = ic.kijun[i];
        if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(atr[i])) continue;
        const double now = ic.tenkan[i] - base1, was = ic.tenkan[i - 1] - ic.kijun[i - 1];
        if (now > 0 && was <= 0 && k[i].c > std::max(a, b)) up.at(i, std::min({a, b, base1}) - 0.1 * atr[i], kNaN);
        if (now < 0 && was >= 0 && k[i].c < std::min(a, b)) down.at(i, -(std::max({a, b, base1}) + 0.1 * atr[i]), kNaN);
    }
    return combine(up, down, k, atr);
}

// ---- Market profile, the lines and the rule ----------------------------------------

Session autoSession(double barSeconds) {
    return barSeconds < 3600 ? Session::Day : barSeconds < 86400 ? Session::Week : Session::Month;
}

Profile marketProfile(const std::vector<Candle>& k, Session session) {
    const size_t n = k.size();
    Profile p;
    for (Series* s : {&p.high, &p.poc, &p.low}) s->assign(n, kNaN);
    if (session == Session::Auto) {
        double bar = kInf;  // the usual spacing: the shortest of the last bars
        for (size_t i = n > 50 ? n - 50 : 1; i < n; ++i) bar = std::min(bar, k[i].t - k[i - 1].t);
        session = autoSession(std::isfinite(bar) ? bar : 0);
    }
    Fires up(n), down(n);
    size_t start = 0;     // of the session bar i is in
    int sessions = 0;     // sessions before it; the first may have begun before the data did
    Area last;
    int above = 0, below = 0;
    bool bought = false, sold = false;
    for (size_t i = 0; i < n; ++i) {
        if (i > 0 && sessionOf(k[i].t, session) != sessionOf(k[i - 1].t, session)) {
            last = sessions > 0 ? valueArea(k, start, i) : Area{};
            ++sessions;
            start = i;
            above = below = 0;
            bought = sold = false;
        }
        p.high[i] = last.high;
        p.poc[i] = last.poc;
        p.low[i] = last.low;
        if (!std::isfinite(last.poc)) continue;
        const double height = last.high - last.low;
        above = k[i].c > last.high ? above + 1 : 0;
        below = k[i].c < last.low ? below + 1 : 0;
        if (above == 2 && !bought && k[start].o < last.high) {
            bought = true;
            up.at(i, last.poc, k[i].c + height);
        }
        if (below == 2 && !sold && k[start].o > last.low) {
            sold = true;
            down.at(i, -last.poc, -(k[i].c - height));
        }
    }
    p.acceptance = combine(up, down, k, atr14(k));
    return p;
}

// ---- Gann HiLo activator -----------------------------------------------------------

HiLo hilo(const std::vector<Candle>& k, int length) {
    const size_t n = k.size(), len = static_cast<size_t>(std::max(1, length));
    HiLo o;
    o.state.assign(n, 0.0);
    o.line.assign(n, kNaN);
    double hi = 0, lo = 0, state = 0;
    for (size_t i = 0; i < n; ++i) {
        if (i >= len) {
            const double ah = hi / static_cast<double>(len), al = lo / static_cast<double>(len);
            if (k[i].c > ah) state = 1;
            else if (k[i].c < al) state = -1;
            if (state != 0) o.line[i] = state > 0 ? al : ah;
        }
        o.state[i] = state;
        hi += k[i].h;
        lo += k[i].l;
        if (i >= len) {
            hi -= k[i - len].h;
            lo -= k[i - len].l;
        }
    }
    return o;
}

// ---- Volume spread analysis ----------------------------------------------------------

Effort effort(const std::vector<Candle>& k, double volume, int pressure) {
    constexpr size_t kLook = 20;
    const size_t n = k.size();
    const Series atr = atr14(k);
    Effort o;
    Fires up(n), down(n);
    Series weight(n, 0.0), signedWeight(n, 0.0);  // relative volume, and that x where the bar closed
    double sum = 0;
    for (size_t i = 0; i < n; ++i) {
        const double v = ind::candleVolume(k[i]), range = k[i].h - k[i].l;
        if (i >= kLook) {
            const double average = sum / static_cast<double>(kLook), rel = average > 0 ? v / average : 0.0;
            weight[i] = std::min(rel, 5.0);
            if (range > 0) signedWeight[i] = weight[i] * (2 * k[i].c - k[i].h - k[i].l) / range;
            const double before = atr[i - 1];
            if (std::isfinite(before) && rel >= volume && range >= 1.3 * before && range > 0) {
                double hi = -kInf, lo = kInf;
                for (size_t q = i - kLook; q < i; ++q) {
                    hi = std::max(hi, k[q].h);
                    lo = std::min(lo, k[q].l);
                }
                const double place = (k[i].c - k[i].l) / range;
                if (place >= 0.7 && k[i].c > hi) up.at(i, k[i].l - 0.1 * before, kNaN);
                if (place <= 0.3 && k[i].c < lo) down.at(i, -(k[i].h + 0.1 * before), kNaN);
            }
            sum -= ind::candleVolume(k[i - kLook]);
        }
        sum += v;
    }
    const Series a = ind::ema(signedWeight, pressure), b = ind::ema(weight, pressure);
    o.pressure.assign(n, kNaN);
    for (size_t i = 0; i < n; ++i)
        if (std::isfinite(a[i])) o.pressure[i] = b[i] > 0 ? a[i] / b[i] : 0.0;
    o.effort = combine(up, down, k, atr);
    return o;
}

// ---- Point and figure ---------------------------------------------------------------

namespace {

struct FigureSide {
    Fires doubleTop, tripleTop;
    Series top, bottom, column, state;
    explicit FigureSide(size_t n)
        : doubleTop(n), tripleTop(n), top(n, kNaN), bottom(n, kNaN), column(n, 0.0), state(n, 0.0) {}
};

FigureSide figureSide(const Series& x, const Series& box) {
    constexpr double kEps = 1e-9;
    constexpr size_t kKeep = 5;
    FigureSide o(x.size());
    double top[kKeep] = {}, bot[kKeep] = {};  // the last columns, newest at the end
    int count = 0, dir = 0;
    double ref = kNaN, b = 0, state = 0;
    bool fired = false;
    auto shift = [&] {
        for (size_t q = 0; q + 1 < kKeep; ++q) {
            top[q] = top[q + 1];
            bot[q] = bot[q + 1];
        }
    };
    double &T = top[kKeep - 1], &B = bot[kKeep - 1];
    for (size_t i = 0; i < x.size(); ++i) {
        o.state[i] = state;
        if (!(box[i] > 0)) continue;
        if (dir == 0) {  // the first column: three boxes from the first close
            if (std::isnan(ref)) {
                ref = x[i];
                b = box[i];
                continue;
            }
            if (std::fabs(x[i] - ref) >= 3 * b) {
                dir = x[i] > ref ? 1 : -1;
                T = dir > 0 ? gridBelow(x[i], b) : ref;
                B = dir < 0 ? gridAbove(x[i], b) : ref;
                count = 1;
            }
            continue;
        }
        bool fresh = false;
        if (dir > 0) {
            if (x[i] >= T + b) {
                T = gridBelow(x[i], b);
            } else if (x[i] <= T - 3 * b) {
                const double t = T;
                shift();
                T = t - b;
                b = box[i];
                B = gridAbove(x[i], b);
                dir = -1;
                fresh = true;
            }
        } else {
            if (x[i] <= B - b) {
                B = gridAbove(x[i], b);
            } else if (x[i] >= B + 3 * b) {
                const double t = B;
                shift();
                B = t + b;
                b = box[i];
                T = gridBelow(x[i], b);
                dir = 1;
                fresh = true;
            }
        }
        if (fresh) {
            ++count;
            fired = false;
        }
        if (dir < 0 && count >= 3 && !fired && B < bot[kKeep - 3] - kEps) {
            state = -1;
            fired = true;
        }
        if (dir > 0 && count >= 3 && !fired && T > top[kKeep - 3] + kEps) {
            state = 1;
            fired = true;
            o.doubleTop.at(i, bot[kKeep - 2] - b, kNaN);
            if (count >= 5 && std::fabs(top[kKeep - 3] - top[kKeep - 5]) <= 1.01 * b)
                o.tripleTop.at(i, bot[kKeep - 2] - b, kNaN);
        }
        o.state[i] = state;
        o.top[i] = T;
        o.bottom[i] = B;
        o.column[i] = dir;
    }
    return o;
}

}  // namespace

PointFigure pointFigure(const std::vector<Candle>& k, double box) {
    const Series atr = atr14(k), size = boxes(k, atr, box);
    FigureSide up = figureSide(logCloses(k, 1), size), down = figureSide(logCloses(k, -1), size);
    PointFigure p;
    p.doubleTop = combine(up.doubleTop, down.doubleTop, k, atr, true);
    p.tripleTop = combine(up.tripleTop, down.tripleTop, k, atr, true);
    p.top = std::move(up.top);
    p.bottom = std::move(up.bottom);
    for (Series* s : {&p.top, &p.bottom})
        for (double& v : *s) v = std::exp(v);
    p.column = std::move(up.column);
    p.state = std::move(up.state);
    return p;
}

// ---- Renko --------------------------------------------------------------------------

namespace {

struct BrickSide {
    Fires breakout;
    Series high, low, state;
    explicit BrickSide(size_t n) : breakout(n), high(n, kNaN), low(n, kNaN), state(n, 0.0) {}
};

BrickSide brickSide(const Series& x, const Series& box) {
    constexpr size_t kLook = 20, kStop = 10;
    constexpr double kEps = 1e-9;
    BrickSide o(x.size());
    Series made;  // the brick closes, in log price
    auto lowest = [&](size_t len) {
        return *std::min_element(made.end() - static_cast<long>(std::min(len, made.size())), made.end());
    };
    auto highest = [&](size_t len) {
        return *std::max_element(made.end() - static_cast<long>(std::min(len, made.size())), made.end());
    };
    double last = kNaN, b = 0, trend = 0;
    int dir = 0;
    long run = 0;  // bricks since the last turn
    for (size_t i = 0; i < x.size(); ++i) {
        const auto show = [&] {
            o.state[i] = trend;
            if (made.size() >= kLook) {
                o.high[i] = highest(kLook);
                o.low[i] = lowest(kLook);
            }
        };
        if (!(box[i] > 0)) {
            show();
            continue;
        }
        if (std::isnan(last)) {
            b = box[i];
            last = gridBelow(x[i], b);
            made.push_back(last);
            show();
            continue;
        }
        const bool turn = (dir > 0 && x[i] <= last - 2 * b) || (dir < 0 && x[i] >= last + 2 * b);
        const int side = turn ? -dir : dir >= 0 && x[i] >= last + b ? 1 : dir <= 0 && x[i] <= last - b ? -1 : 0;
        if (side == 0) {
            show();
            continue;
        }
        const double hi = highest(kLook), lo = lowest(kLook), stopLow = lowest(kStop);
        // The turn itself uses up one brick; the bricks after it have the size of now.
        const double from = turn ? last + side * b : last;
        if (turn) {
            b = box[i];
            run = 0;
        }
        const double to = side > 0 ? gridBelow(x[i], b) : gridAbove(x[i], b);
        const long bricks = std::max(1L, std::lround(side * (to - from) / b)), steps = std::min(bricks, 400L);
        const double step = static_cast<double>(bricks) / static_cast<double>(steps) * b;
        for (long q = steps; q-- > 0;) made.push_back(to - side * step * static_cast<double>(q));
        const long before = run;
        run += steps;
        last = to;
        dir = side;
        if (made.size() >= kLook + 2) {
            if (last < lo - kEps) trend = -1;
            if (last > hi + kEps) {
                if (trend <= 0 || before == 0) o.breakout.at(i, stopLow - 0.05 * b, kNaN);
                trend = 1;
            }
        }
        show();
    }
    return o;
}

}  // namespace

Bricks bricks(const std::vector<Candle>& k, double box) {
    const Series atr = atr14(k), size = boxes(k, atr, box);
    BrickSide up = brickSide(logCloses(k, 1), size), down = brickSide(logCloses(k, -1), size);
    Bricks o;
    o.breakout = combine(up.breakout, down.breakout, k, atr, true);
    o.high = std::move(up.high);
    o.low = std::move(up.low);
    for (Series* s : {&o.high, &o.low})
        for (double& v : *s) v = std::exp(v);
    o.state = std::move(up.state);
    return o;
}

// ---- Andrews' pitchfork -------------------------------------------------------------

namespace {

Fires forkSide(const Side& s, const Series& atr, int swing, bool schiff, Pitchfork* draw) {
    const size_t n = s.c.size();
    Fires out(n);
    levels::ZigZag z(swing);
    Pitchfork::Fork f;
    bool active = false, up = false, done = false, touched = false;
    size_t born = 0;
    for (size_t i = 1; i < n; ++i) {
        const bool changed = z.update(s.h, s.l, i);
        const double x = atr[i];
        if (!std::isfinite(x)) continue;
        const size_t m = z.list.size();
        if (changed) {
            active = m >= 3 && std::fabs(z.list[m - 2].price - z.list[m - 3].price) >= 2 * x;
            if (active) {
                for (size_t q = 0; q < 3; ++q) {
                    f.bar[q] = z.list[m - 3 + q].bar;
                    f.price[q] = z.list[m - 3 + q].price;
                }
                up = !z.list[m - 1].high;  // low, high, low: a fork pointing up
                born = i;
                done = touched = false;
                const double b0 = static_cast<double>(f.bar[0]), b1 = static_cast<double>(f.bar[1]);
                f.middleBar = (b1 + static_cast<double>(f.bar[2])) / 2;
                f.middle = (f.price[1] + f.price[2]) / 2;
                const double hx = schiff ? (b0 + b1) / 2 : b0;
                const double hy = schiff ? (f.price[0] + f.price[1]) / 2 : f.price[0];
                f.slope = f.middleBar > hx ? (f.middle - hy) / (f.middleBar - hx) : kNaN;
                // The median may have been reached before the last swing was known.
                for (size_t q = f.bar[2] + 1; q <= i; ++q) {
                    const double v = f.median(static_cast<double>(q));
                    if (s.l[q] <= v && v <= s.h[q]) touched = true;
                }
                f.from = i;
                if (draw && std::isfinite(f.slope)) draw->forks.push_back(f);
            }
        }
        if (active && i - born > 3 * (f.bar[2] - f.bar[0])) active = false;
        if (!active || !std::isfinite(f.slope)) continue;
        const double bi = static_cast<double>(i);
        const double median = f.median(bi);
        const double edge = f.price[2] + f.slope * (bi - static_cast<double>(f.bar[2]));  // through the last swing
        if (draw) {
            const double other = f.price[1] + f.slope * (bi - static_cast<double>(f.bar[1]));
            draw->forks.back().to = i;
            draw->median[i] = median;
            draw->upper[i] = std::max(edge, other);
            draw->lower[i] = std::min(edge, other);
        }
        if (!up && !done && !touched && i > born && s.c[i] > edge) {
            done = true;
            const double low = *std::min_element(s.l.begin() + static_cast<long>(f.bar[2]), s.l.begin() + static_cast<long>(i) + 1);
            out.at(i, low - 0.1 * x, s.c[i] + (edge - median));
        }
        if (s.l[i] <= median && median <= s.h[i]) touched = true;
    }
    return out;
}

}  // namespace

Pitchfork pitchfork(const std::vector<Candle>& k, int swing, bool schiff) {
    Pitchfork p;
    for (Series* s : {&p.median, &p.upper, &p.lower}) s->assign(k.size(), kNaN);
    const Series atr = atr14(k);
    const Fires up = forkSide(sideOf(k, false), atr, swing, schiff, &p);
    const Fires down = forkSide(sideOf(k, true), atr, swing, schiff, nullptr);
    p.hagopian = combine(up, down, k, atr);
    return p;
}

// ---- Smart-money structure ----------------------------------------------------------

namespace {

struct StructureSide {
    Fires bos, choch;
    Series high, low, state;
    explicit StructureSide(size_t n) : bos(n), choch(n), high(n, kNaN), low(n, kNaN), state(n, 0.0) {}
};

StructureSide structureSide(const Side& s, const Series& atr, int swing, std::vector<Structure::Break>* breaks) {
    const size_t n = s.c.size();
    StructureSide o(n);
    levels::ZigZag z(swing);
    size_t brokenHigh = SIZE_MAX, brokenLow = SIZE_MAX;
    int trend = 0;
    for (size_t i = 0; i < n; ++i) {
        z.update(s.h, s.l, i);
        const levels::Swing *hi = lastSwing(z, true), *lo = lastSwing(z, false);
        if (hi) o.high[i] = hi->price;
        if (lo) o.low[i] = lo->price;
        if (!std::isfinite(atr[i])) continue;
        if (lo && lo->bar != brokenLow && s.c[i] < lo->price) {
            if (breaks) breaks->push_back({lo->bar, i, lo->price, false, trend >= 0});
            trend = -1;
            brokenLow = lo->bar;
        }
        if (hi && hi->bar != brokenHigh && s.c[i] > hi->price) {
            if (breaks) breaks->push_back({hi->bar, i, hi->price, true, trend <= 0});
            Fires& f = trend > 0 ? o.bos : o.choch;
            brokenHigh = hi->bar;
            trend = 1;
            const double low = *std::min_element(s.l.begin() + static_cast<long>(hi->bar), s.l.begin() + static_cast<long>(i) + 1);
            f.at(i, low - 0.1 * atr[i], s.c[i] + (hi->price - low));
        }
        o.state[i] = trend;
    }
    return o;
}

}  // namespace

Structure structure(const std::vector<Candle>& k, int swing) {
    const Series atr = atr14(k);
    Structure o;
    StructureSide up = structureSide(sideOf(k, false), atr, swing, &o.breaks);
    const StructureSide down = structureSide(sideOf(k, true), atr, swing, nullptr);
    o.bos = combine(up.bos, down.bos, k, atr);
    o.choch = combine(up.choch, down.choch, k, atr);
    o.high = std::move(up.high);
    o.low = std::move(up.low);
    o.state = std::move(up.state);
    return o;
}

}  // namespace cw::methods
