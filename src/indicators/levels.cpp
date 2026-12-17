#include "indicators/levels.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "indicators/compass.hpp"

namespace cw::levels {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// Wilder's ATR, seeded with the average true range of the first n bars.
Series wilderAtr(const std::vector<double>& h, const std::vector<double>& l, const std::vector<double>& c, int n) {
    Series out(c.size(), kNaN);
    double sum = 0;
    double a = kNaN;
    for (size_t i = 0; i < c.size(); ++i) {
        double tr = h[i] - l[i];
        if (i > 0) tr = std::max({tr, std::fabs(h[i] - c[i - 1]), std::fabs(l[i] - c[i - 1])});
        if (i < static_cast<size_t>(n)) {
            sum += tr;
            if (i + 1 == static_cast<size_t>(n)) a = sum / n;
        } else {
            a = (a * (n - 1) + tr) / n;
        }
        out[i] = a;
    }
    return out;
}

uint64_t mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// Research placebo: a fixed 1-3% shift, up or down, for the level `key`.
double placeboFactor(uint64_t key, int seed) {
    if (seed == 0) return 1.0;
    const uint64_t r = mix(key ^ mix(static_cast<uint64_t>(seed)));
    const double u = static_cast<double>(r >> 11) / 9007199254740992.0;  // [0, 1)
    const double size = 0.01 + 0.02 * u;
    return (r & 1) ? 1.0 + size : 1.0 - size;
}

struct Level {
    double price = 0;
    double weight = 1;
    uint64_t source = 0;  // levels of one source count once in a zone
};

// Greedy clustering: from the lowest level up, a zone takes every level within
// `tol` of its first one; it is kept when its distinct sources weigh `need`.
std::vector<Zone> cluster(std::vector<Level> lv, double tol, double need) {
    std::vector<Zone> out;
    if (!(tol > 0)) return out;
    std::sort(lv.begin(), lv.end(), [](const Level& a, const Level& b) { return a.price < b.price; });
    size_t k = 0;
    std::vector<std::pair<uint64_t, double>> seen;
    while (k < lv.size()) {
        size_t e = k;
        while (e + 1 < lv.size() && lv[e + 1].price - lv[k].price <= tol) ++e;
        seen.clear();
        for (size_t q = k; q <= e; ++q) {
            auto it = std::find_if(seen.begin(), seen.end(), [&](const auto& s) { return s.first == lv[q].source; });
            if (it == seen.end()) seen.push_back({lv[q].source, lv[q].weight});
            else it->second = std::max(it->second, lv[q].weight);
        }
        double w = 0;
        for (const auto& s : seen) w += s.second;
        if (w >= need - 1e-9) {
            out.push_back({lv[k].price, lv[e].price, w});
            k = e + 1;
        } else {
            ++k;
        }
    }
    return out;
}

// Per-bar output from a zone book that changes over time.
class Emitter {
public:
    Emitter(const std::vector<Candle>& c, Out& o, const Series& atr) : c_(c), o_(o), atr_(atr) {
        const size_t n = c.size();
        o.supLo.assign(n, kNaN);
        o.supHi.assign(n, kNaN);
        o.resLo.assign(n, kNaN);
        o.resHi.assign(n, kNaN);
        o.supStrength.assign(n, kNaN);
        o.resStrength.assign(n, kNaN);
        o.bounce.assign(n, kNaN);
        o.breakout.assign(n, kNaN);
    }

    // Before the zones change at bar i: the signals, against bar i-1's zones.
    void signal(size_t i) {
        const double a = atr_[i];
        if (i == 0 || !std::isfinite(a) || a <= 0) return;
        const Candle& k = c_[i];
        double b = 0, br = 0;
        const double sLo = o_.supLo[i - 1], sHi = o_.supHi[i - 1];
        const double rLo = o_.resLo[i - 1], rHi = o_.resHi[i - 1];
        if (std::isfinite(sHi)) {
            if (k.l <= sHi + 0.1 * a && k.l >= sLo - 0.5 * a && k.c > sHi && k.c > k.o) b = 1;
            if (k.c < sLo && k.c < k.o) br = -1;
        }
        if (std::isfinite(rLo)) {
            if (k.h >= rLo - 0.1 * a && k.h <= rHi + 0.5 * a && k.c < rLo && k.c < k.o) b = b > 0 ? 0 : -1;
            if (k.c > rHi && k.c > k.o) br = br < 0 ? 0 : 1;
        }
        o_.bounce[i] = b;
        o_.breakout[i] = br;
    }

    // After the zones changed at bar i: the nearest zone each side of its close.
    void show(size_t i, const std::vector<Zone>& zones) {
        const double px = c_[i].c;
        const Zone* sup = nullptr;
        const Zone* res = nullptr;
        for (const Zone& z : zones) {
            if (z.hi < px && (!sup || z.hi > sup->hi)) sup = &z;
            if (z.lo > px && (!res || z.lo < res->lo)) res = &z;
        }
        if (sup) {
            o_.supLo[i] = sup->lo;
            o_.supHi[i] = sup->hi;
            o_.supStrength[i] = sup->strength;
        }
        if (res) {
            o_.resLo[i] = res->lo;
            o_.resHi[i] = res->hi;
            o_.resStrength[i] = res->strength;
        }
    }

private:
    const std::vector<Candle>& c_;
    Out& o_;
    const Series& atr_;
};

// Alternating swing highs and lows of one size, built bar by bar.
class ZigZag {
public:
    explicit ZigZag(int swing) : L_(swing) {}

    // Swings confirmed at the close of bar i; true when the list changed.
    bool update(const std::vector<double>& h, const std::vector<double>& l, size_t i) {
        const size_t L = static_cast<size_t>(L_);
        if (i < 2 * L) return false;
        const size_t j = i - L;
        bool isHigh = true, isLow = true;
        for (size_t q = j - L; q < j; ++q) {
            if (h[q] >= h[j]) isHigh = false;
            if (l[q] <= l[j]) isLow = false;
        }
        for (size_t q = j + 1; q <= i; ++q) {
            if (h[q] > h[j]) isHigh = false;
            if (l[q] < l[j]) isLow = false;
        }
        bool changed = false;
        // An outside bar can be both: take first the kind the list does not end with.
        const bool lowFirst = !list.empty() && list.back().high;
        for (int pass = 0; pass < 2; ++pass) {
            const bool wantHigh = (pass == 0) != lowFirst;
            if (wantHigh ? !isHigh : !isLow) continue;
            Swing s{j, i, wantHigh ? h[j] : l[j], wantHigh};
            if (!list.empty() && list.back().high == wantHigh) {
                Swing& last = list.back();
                if (wantHigh ? s.price > last.price : s.price < last.price) {
                    last = s;
                    changed = true;
                }
            } else {
                list.push_back(s);
                changed = true;
            }
        }
        return changed;
    }

    std::vector<Swing> list;

private:
    int L_;
};

// ---- Calendar blocks for higher timeframes (UTC) -------------------------------

constexpr double kWeek = 604800, kMonth = 2592000, kMondayOffset = 345600;  // 1970-01-05 was a Monday

// Days since 1970-01-01 of a civil date, and back (H. Hinnant's algorithms).
long long daysFromCivil(long long y, unsigned m, unsigned d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<long long>(doe) - 719468;
}

void civilFromDays(long long z, long long* y, unsigned* m) {
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = static_cast<long long>(yoe) + era * 400 + (*m <= 2);
}

// The block of length `tf` holding time t: its id and its end time.
long long blockOf(double t, double tf, double* end) {
    if (tf == kMonth) {
        long long y;
        unsigned m;
        civilFromDays(static_cast<long long>(std::floor(t / 86400.0)), &y, &m);
        const long long ny = m == 12 ? y + 1 : y;
        const unsigned nm = m == 12 ? 1 : m + 1;
        *end = static_cast<double>(daysFromCivil(ny, nm, 1)) * 86400.0;
        return y * 12 + (m - 1);
    }
    const double off = tf == kWeek ? kMondayOffset : 0;
    const long long id = static_cast<long long>(std::floor((t - off) / tf));
    *end = static_cast<double>(id + 1) * tf + off;
    return id;
}

// Candles of a higher timeframe, closed as the chart's bars complete them.
struct Htf {
    double tf = 0;
    double weight = 1;
    long long id = std::numeric_limits<long long>::min();
    double end = 0;
    bool open = false;
    double o = 0, h = 0, l = 0, c = 0;
    std::vector<double> H, L, C;
    std::vector<Level> highs, lows;  // newest last
    double atr = kNaN, atrSum = 0;

    // Adds chart bar k; returns true when a new swing was found.
    bool add(const Candle& k, double barSec, int keep, int placebo, int tag) {
        bool found = false;
        double e = 0;
        const long long b = blockOf(k.t, tf, &e);
        if (open && b != id) found |= close(keep, placebo, tag);
        if (!open) {
            open = true;
            id = b;
            end = e;
            o = k.o;
            h = k.h;
            l = k.l;
        } else {
            h = std::max(h, k.h);
            l = std::min(l, k.l);
        }
        c = k.c;
        if (k.t + barSec >= end - 0.5) found |= close(keep, placebo, tag);
        return found;
    }

    bool close(int keep, int placebo, int tag) {
        open = false;
        const size_t n = H.size();
        const double tr = n == 0 ? h - l : std::max({h - l, std::fabs(h - C.back()), std::fabs(l - C.back())});
        H.push_back(h);
        L.push_back(l);
        C.push_back(c);
        if (n < 14) {
            atrSum += tr;
            if (n + 1 == 14) atr = atrSum / 14;
        } else {
            atr = (atr * 13 + tr) / 14;
        }
        // A swing 2 candles back: above (below) the 2 before and not exceeded by the 2 after.
        if (H.size() < 5) return false;
        const size_t j = H.size() - 3;
        bool hi = H[j] > H[j - 1] && H[j] > H[j - 2] && H[j] >= H[j + 1] && H[j] >= H[j + 2];
        bool lo = L[j] < L[j - 1] && L[j] < L[j - 2] && L[j] <= L[j + 1] && L[j] <= L[j + 2];
        const uint64_t key = (static_cast<uint64_t>(tag) << 40) ^ (static_cast<uint64_t>(j) << 1);
        if (hi) push(highs, {H[j] * placeboFactor(key, placebo), weight, key}, keep);
        if (lo) push(lows, {L[j] * placeboFactor(key | 1, placebo), weight, key | 1}, keep);
        return hi || lo;
    }

    static void push(std::vector<Level>& v, Level lv, int keep) {
        v.push_back(lv);
        if (v.size() > static_cast<size_t>(keep)) v.erase(v.begin());
    }
};

void split(const std::vector<Candle>& c, std::vector<double>* h, std::vector<double>* l, std::vector<double>* cl) {
    h->resize(c.size());
    l->resize(c.size());
    cl->resize(c.size());
    for (size_t i = 0; i < c.size(); ++i) {
        (*h)[i] = c[i].h;
        (*l)[i] = c[i].l;
        (*cl)[i] = c[i].c;
    }
}

}  // namespace

std::vector<Swing> swings(const std::vector<double>& h, const std::vector<double>& l, int swing) {
    ZigZag z(std::max(1, swing));
    for (size_t i = 0; i < h.size(); ++i) z.update(h, l, i);
    return z.list;
}

Out fibClusters(const std::vector<Candle>& c, const FibParams& p) {
    Out o;
    std::vector<double> h, l, cl;
    split(c, &h, &l, &cl);
    const Series atr = wilderAtr(h, l, cl, 14);
    Emitter em(c, o, atr);
    static constexpr int kSizes[] = {5, 13, 34};
    static constexpr double kRetrace[] = {0.382, 0.5, 0.618, 0.786};
    static constexpr double kExtend[] = {1.272, 1.618};
    std::vector<ZigZag> zz;
    for (int s : kSizes) zz.emplace_back(s);
    const int legs = std::clamp(p.legs, 1, 12);
    std::vector<Zone> zones;
    bool dirty = false;
    std::vector<Level> lv;
    for (size_t i = 0; i < c.size(); ++i) {
        em.signal(i);
        for (auto& z : zz) dirty |= z.update(h, l, i);
        if (dirty && std::isfinite(atr[i]) && atr[i] > 0) {
            dirty = false;
            lv.clear();
            std::vector<std::pair<size_t, size_t>> used;  // legs by their swing bars
            for (const auto& z : zz) {
                const auto& s = z.list;
                for (int k = 0; k < legs && static_cast<size_t>(k) + 1 < s.size(); ++k) {
                    const Swing& b = s[s.size() - 1 - static_cast<size_t>(k)];
                    const Swing& a = s[s.size() - 2 - static_cast<size_t>(k)];
                    if (std::find(used.begin(), used.end(), std::make_pair(a.bar, b.bar)) != used.end()) continue;
                    used.push_back({a.bar, b.bar});
                    const uint64_t src = (static_cast<uint64_t>(a.bar) << 32) ^ static_cast<uint64_t>(b.bar);
                    const double d = b.price - a.price;
                    int r = 0;
                    for (double f : kRetrace)
                        lv.push_back({(b.price - f * d) * placeboFactor(src * 16 + r++, p.placebo), 1, src});
                    for (double f : kExtend)
                        lv.push_back({(a.price + f * d) * placeboFactor(src * 16 + r++, p.placebo), 1, src});
                }
            }
            zones = cluster(lv, p.zoneAtr * atr[i], std::max(1, p.minHits));
        }
        em.show(i, zones);
    }
    o.zones = zones;
    return o;
}

void mtfTimeframes(double barSeconds, double* htf1, double* htf2) {
    *htf1 = *htf2 = 0;
    if (barSeconds < 59) return;
    if (barSeconds <= 900) {
        *htf1 = 3600;
        *htf2 = 14400;
    } else if (barSeconds <= 3600) {
        *htf1 = 14400;
        *htf2 = 86400;
    } else if (barSeconds <= 21600) {
        *htf1 = 86400;
        *htf2 = kWeek;
    } else if (barSeconds <= 86400) {
        *htf1 = kWeek;
        *htf2 = kMonth;
    }
}

Out mtfLevels(const std::vector<Candle>& c, const MtfParams& p) {
    Out o;
    std::vector<double> h, l, cl;
    split(c, &h, &l, &cl);
    const Series atr = wilderAtr(h, l, cl, 14);
    Emitter em(c, o, atr);
    const double barSec = compass::guessBarSeconds(c);
    Htf t1, t2;
    mtfTimeframes(barSec, &t1.tf, &t2.tf);
    if (t1.tf <= 0) {
        for (size_t i = 0; i < c.size(); ++i) em.signal(i);
        return o;
    }
    t1.weight = 1;
    t2.weight = 2;
    const int keep = std::clamp(p.pivots, 1, 50);
    std::vector<Zone> zones;
    std::vector<Level> lv;
    bool dirty = false;
    for (size_t i = 0; i < c.size(); ++i) {
        em.signal(i);
        dirty |= t1.add(c[i], barSec, keep, p.placebo, 1);
        dirty |= t2.add(c[i], barSec, keep, p.placebo, 2);
        if (dirty && std::isfinite(t1.atr) && t1.atr > 0) {
            dirty = false;
            lv.clear();
            for (const Htf* t : {&t1, &t2}) {
                lv.insert(lv.end(), t->highs.begin(), t->highs.end());
                lv.insert(lv.end(), t->lows.begin(), t->lows.end());
            }
            zones = cluster(lv, p.zoneAtr * t1.atr, p.minStrength);
        }
        em.show(i, zones);
    }
    o.zones = zones;
    return o;
}

}  // namespace cw::levels
