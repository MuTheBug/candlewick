// What the learned engine sees of a coin: the 211 readings of strategy/appengine3.py, value for value.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>

#include "auto/learned_parts.hpp"
#include "core/util.hpp"

namespace cw::learned {

constexpr std::array<const char*, kReadings> kList = {
    "move 1h", "move 4h", "own 4h", "market 4h", "move 12h", "move 24h", "own 24h", "market 24h", "move 72h", "own 72h", "move 168h",
    "own 168h", "market 168h", "move 336h", "move 720h", "own 720h", "market 720h", "move 1440h", "low", "high", "worst hour of 24",
    "best hour of 24", "turnover 1h/168h", "turnover 4h/168h", "turnover 24h/720h", "turnover 168h/1440h", "funding 24h", "funding 168h",
    "funding 720h", "funding 24h less 168h", "premium 4h", "premium 24h", "place in range 24h", "place in range 168h",
    "place in range 720h", "place in range 2160h", "volatility 24h/usual", "volatility 168h/1440h", "volatility", "turnover", "age",
    "beta", "share of own movement", "steadiness 336h", "steadiness 720h", "closes high 120h", "herd", "market volatility",
    "share rising 720h", "hour", "weekday", "beyond peers 1h", "beyond peers 4h", "beyond peers 12h", "beyond peers 24h",
    "beyond peers 72h", "beyond peers 168h", "beyond peers 720h", "peers say 1h", "peers say 4h", "peers say 24h", "share beyond peers",
    "open interest 1h", "open interest 4h", "own open interest 4h", "open interest 12h", "open interest 24h", "own open interest 24h",
    "open interest 72h", "open interest 168h", "own open interest 168h", "open interest 720h", "open interest with the move 4h",
    "open interest with the move 24h", "open interest with the move 168h", "open interest in days of turnover",
    "open interest against usual", "accounts long", "own accounts long", "accounts long against usual", "accounts long 1h",
    "accounts long 4h", "accounts long 24h", "accounts long 72h", "accounts long 168h", "all accounts long", "all open interest 24h",
    "same hours 5d", "same hours 10d", "same hours 20d", "same hours 40d", "same half day 10d", "same half day 40d",
    "same hours of the week 4w", "same day of the week 4w", "same hours of the week 8w", "same day of the week 8w", "premium 72h",
    "premium 168h", "premium 720h", "premium 4h less 24h", "premium 24h less 168h", "premium 168h less 720h", "premium against usual",
    "premium jumpiness", "premium of bitcoin", "best 4h of 7d", "worst 4h of 7d", "skew 7d", "best 4h of 30d", "worst 4h of 30d",
    "skew 30d", "kurtosis 30d", "goes on 4h 7d", "goes on 4h 30d", "goes on 4h 90d", "goes on 24h 90d", "money flow 4h",
    "turnover on rises 4h", "money flow 24h", "turnover on rises 24h", "money flow 168h", "turnover on rises 168h", "money flow 720h",
    "turnover on rises 720h", "price against paid 24h", "price against paid 168h", "price against paid 720h", "price against paid 2160h",
    "illiquid 24h/720h", "turnover jumpiness 168h", "move 2160h", "move 4320h", "below its highest ever", "above its half-year low",
    "beta when falling less rising", "goes with the market 72h", "goes with the market 720h", "bitcoin 4h", "coins less bitcoin 4h",
    "ether less bitcoin 4h", "bitcoin 24h", "coins less bitcoin 24h", "ether less bitcoin 24h", "bitcoin 168h",
    "coins less bitcoin 168h", "ether less bitcoin 168h", "spread of the coins 24h", "spread of the coins 168h", "all turnover 24h/720h",
    "number of coins", "place in range 4320h", "hours since the half-year high", "hours since the month's high",
    "hours since the month's low", "own turnover 1h/168h", "own turnover 4h/168h", "own turnover 24h/720h",
    "turnover with size of moves 168h", "turnover change with moves 168h", "turnover with price 168h",
    "turnover with size of moves 720h", "turnover change with moves 720h", "turnover with price 720h", "busiest hour of 24h",
    "move where it was traded 24h", "busiest hour of 168h", "move where it was traded 168h", "illiquidity 168h",
    "rises against falls 24h", "ranges against moves 24h", "rises against falls 168h", "ranges against moves 168h",
    "rises against falls 720h", "ranges against moves 720h", "volatility 4h/usual", "jumpiness of ranges 168h",
    "jumpiness of ranges 720h", "range 24h", "biggest hour of 720h", "goes on 1h 168h", "goes on 1h 720h", "late reaction, last hour",
    "late reaction to come, last hour", "late reaction, last 4 hours", "late reaction to come, last 4 hours", "own funding 24h",
    "all funding 24h", "own funding 168h", "all funding 168h", "funding 24h in its range", "funding 720h less 2160h", "own premium 4h",
    "own premium 24h", "all premium 24h", "premium 24h in its range", "open interest in its range 720h",
    "open interest in its range 2160h", "own open interest 336h", "open interest with price 7d", "open interest with price 30d",
    "accounts long in their range 720h", "accounts long 720h", "own accounts long 24h", "accounts long with price 30d",
    "share of all open interest against usual", "bitcoin 720h", "coins less bitcoin 720h", "bitcoin's volatility 24h/usual",
    "share rising 24h", "share rising 168h"
};
const std::array<const char*, kReadings> kNames = kList;

namespace parts {

using namespace series;

namespace {

consteval size_t col(const char* name) {
    for (size_t i = 0; i < kList.size(); ++i) {
        size_t c = 0;
        while (name[c] && kList[i][c] == name[c]) ++c;
        if (name[c] == kList[i][c]) return i;
    }
    throw "no such reading";
}
constexpr size_t kField = col("beyond peers 1h"), kPeers = 11;  // what a coin does beyond its peers
constexpr size_t kInterest = col("open interest 1h");           // open interest and accounts
constexpr size_t kMore = col("same hours 5d"), kMore2 = col("place in range 4320h");

// Running sum of a column without gaps.
struct Run {
    Vec s;
    explicit Run(size_t n) : s(n + 1, 0.0) {}
    void put(size_t i, double x) { s[i + 1] = s[i] + x; }
    double over(size_t i, size_t k) const { return i + 1 >= k ? s[i + 1] - s[i + 1 - k] : kNaN; }
};

// Running sums of a column and how many of its values are known.
struct Sums {
    Vec s;
    std::vector<int> n;
    explicit Sums(size_t size) : s(size + 1, 0.0), n(size + 1, 0) {}
    explicit Sums(const Vec& x) : Sums(x.size()) {
        for (size_t i = 0; i < x.size(); ++i) put(i, x[i]);
    }
    void put(size_t i, double x) {
        const bool has = ok(x);
        s[i + 1] = s[i] + (has ? x : 0.0);
        n[i + 1] = n[i] + has;
    }
    size_t start(size_t i, size_t k) const { return i + 1 >= k ? i + 1 - k : 0; }
    int count(size_t i, size_t k) const { return n[i + 1] - n[start(i, k)]; }
    // Over the last k values up to i; NaN with fewer than `need` known.
    double sum(size_t i, size_t k, int need) const { return count(i, k) >= std::max(need, 1) ? s[i + 1] - s[start(i, k)] : kNaN; }
    double mean(size_t i, size_t k, int need) const { return sum(i, k, need) / count(i, k); }
};

// The spread of a column's last values from its running sums and those of its squares.
double spread(const Sums& x, const Sums& xx, size_t i, size_t k, int need) {
    const int n = x.count(i, k);
    if (n < std::max(need, 2)) return kNaN;
    const double m = x.sum(i, k, need) / n;
    return std::sqrt(std::max((xx.sum(i, k, need) / n - m * m) * n / (n - 1), 0.0));
}

// Two columns where both are known: what their correlation over a stretch takes.
struct Twins {
    std::vector<std::array<double, 6>> s;  // running sums: how many, x, y, xx, yy, xy
    explicit Twins(size_t n) : s(n + 1) {}
    void put(size_t i, double x, double y) {
        s[i + 1] = s[i];
        if (!std::isfinite(x) || !std::isfinite(y)) return;
        auto& a = s[i + 1];
        a[0] += 1;
        a[1] += x;
        a[2] += y;
        a[3] += x * x;
        a[4] += y * y;
        a[5] += x * y;
    }
    double value(size_t i, size_t k) const {
        if (i + 1 < k) return kNaN;
        const auto &a = s[i + 1], &b = s[i + 1 - k];
        const double n = a[0] - b[0];
        if (!(n >= static_cast<double>(k / 3))) return kNaN;
        const double x = (a[1] - b[1]) / n, y = (a[2] - b[2]) / n;
        return ((a[5] - b[5]) / n - x * y) / std::sqrt(std::max(((a[3] - b[3]) / n - x * x) * ((a[4] - b[4]) / n - y * y), 1e-18));
    }
};

// Tells f(i, how many are known, where) of the lowest of the last k values (sign 1) or the highest (sign -1), the latest
// of equal ones, for i from `from` on.
template <class F>
void slide(const Vec& x, size_t k, double sign, size_t from, F f) {
    std::vector<size_t> q(x.size());
    size_t head = 0, tail = 0;
    int known = 0;
    for (size_t start = from + 1 >= k ? from + 1 - k : 0, i = start; i < x.size(); ++i) {
        if (i >= start + k && ok(x[i - k])) --known;
        while (head < tail && q[head] + k <= i) ++head;
        if (ok(x[i])) {
            ++known;
            while (head < tail && sign * x[q[tail - 1]] >= sign * x[i]) --tail;
            q[tail++] = i;
        }
        if (i >= from) f(i, known, head < tail ? static_cast<long>(q[head]) : -1L);
    }
}
Vec extreme(const Vec& x, size_t k, int need, double sign, size_t from) {
    Vec out(x.size(), kNaN);
    slide(x, k, sign, from, [&](size_t i, int known, long at) {
        if (at >= 0 && known >= need) out[i] = x[static_cast<size_t>(at)];
    });
    return out;
}
Vec since(const Vec& x, size_t k, double sign, size_t from) {
    Vec out(x.size(), kNaN);
    slide(x, k, sign, from, [&](size_t i, int, long at) {
        if (at >= 0) out[i] = static_cast<double>(i) - static_cast<double>(at);
    });
    return out;
}
// Where a column stands between its lowest and highest of the last k values.
struct Range {
    Vec lo, hi;
    Range(const Vec& x, size_t k, int need, size_t from) : lo(extreme(x, k, need, 1, from)), hi(extreme(x, k, need, -1, from)) {}
    double place(size_t i, double x) const { return hi[i] > lo[i] ? (x - lo[i]) / (hi[i] - lo[i]) : kNaN; }
};

// Fading ratio of two sums that weigh alike (half-life 30 days, from the 240th hour on).
struct Fading {
    double top = 0;
    Vec out;
    explicit Fading(size_t n) : out(n, kNaN) {}
    // `below`: the mean of the other column as series::ewmMean gives it.
    void put(size_t i, double x, const Vec& weights, double below) {
        static const double keep = std::pow(0.5, 1.0 / 720);
        top = top * keep + x;
        if (i >= 239) out[i] = top / weights[i] / below;
    }
};
// The weights of such a mean: 1 + keep + keep^2 + ...
Vec weighing(size_t n) {
    static const double keep = std::pow(0.5, 1.0 / 720);
    Vec w(n);
    double s = 0;
    for (double& x : w) x = s = s * keep + 1;
    return w;
}

// Open interest or accounts as logs, known an hour late, gaps of up to 3 hours filled.
Vec late(const std::vector<float>& x) {
    Vec out(x.size(), kNaN);
    double last = kNaN;
    int gap = 0;
    for (size_t i = 1; i < x.size(); ++i) {
        if (x[i - 1] > 0) {
            last = std::log(static_cast<double>(x[i - 1]));
            gap = 0;
        } else {
            ++gap;
        }
        if (gap <= 3) out[i] = last;
    }
    return out;
}

Vec widened(const std::vector<float>& x) { return Vec(x.begin(), x.end()); }
double sign(double x) { return ok(x) ? (x > 0) - (x < 0) : kNaN; }
double finite(double x) { return std::isfinite(x) ? x : kNaN; }

}  // namespace

Tide::Tide(const Market& mk) : n(mk.hours()) {
    const Clock clock(mk);
    struct Part {
        Vec rs, zs, zz, q, oi;
        std::vector<int> nr, nz, nu, up;
        explicit Part(size_t n) : rs(n, 0.0), zs(n, 0.0), zz(n, 0.0), q(n, 0.0), oi(n, 0.0), nr(n, 0), nz(n, 0), nu(n, 0), up(n, 0) {}
    };
    std::vector<Part> part(4, Part(n));  // always four, so that the sums come out the same everywhere
    together(part.size(), [&](size_t p) {
        Part& s = part[p];
        for (size_t j = p; j < mk.coins.size(); j += part.size()) {
            const Coin& k = mk.coins[j];
            if (std::none_of(k.member.begin(), k.member.end(), [](char x) { return x != 0; })) continue;
            const Track t(k);
            const Vec oi = late(k.interest);
            for (size_t i = 0; i < n; ++i) {
                if (!in(k.member, clock.day(i)) || !ok(t.c[i])) continue;
                ++s.nu[i];
                s.up[i] += i >= 719 && t.total(i, 720) > 0;
                if (!std::isnan(k.turnover[i])) s.q[i] += k.turnover[i] / kShare;
                if (ok(oi[i])) s.oi[i] += std::exp(oi[i]) * t.c[i];
                if (!ok(t.r[i])) continue;
                s.rs[i] += t.r[i];
                ++s.nr[i];
                const double z = t.r[i] / t.v[i - 1];
                if (!ok(z)) continue;
                const double y = std::clamp(z, -5.0, 5.0);
                s.zs[i] += y;
                s.zz[i] += y * y;
                ++s.nz[i];
            }
        }
    });
    for (size_t p = 1; p < part.size(); ++p)
        for (size_t i = 0; i < n; ++i) {
            Part &a = part[0], &b = part[p];
            a.rs[i] += b.rs[i], a.zs[i] += b.zs[i], a.zz[i] += b.zz[i], a.q[i] += b.q[i], a.oi[i] += b.oi[i];
            a.nr[i] += b.nr[i], a.nz[i] += b.nz[i], a.nu[i] += b.nu[i], a.up[i] += b.up[i];
        }
    const Part& s = part[0];
    m.assign(n, 0.0);
    Vec up(n), down(n), square(n), a(n, kNaN), b(n, kNaN), lastSq(n), last4Sq(n);
    for (Vec* x : {&sum, &sq2, &turnover, &btc, &btc2, &eth}) x->assign(n + 1, 0.0);
    for (Vec* x : {&rising, &last, &last4, &interest, &coins}) x->assign(n, 0.0);
    for (size_t i = 0; i < n; ++i) {
        if (s.nr[i]) m[i] = s.rs[i] / s.nr[i];
        sum[i + 1] = sum[i] + m[i];
        square[i] = m[i] * m[i];
        sq2[i + 1] = sq2[i] + square[i];
        up[i] = m[i] > 0 ? square[i] : 0;
        down[i] = m[i] < 0 ? square[i] : 0;
        coins[i] = s.nu[i];
        rising[i] = s.nu[i] ? static_cast<double>(s.up[i]) / s.nu[i] : kNaN;
        turnover[i + 1] = turnover[i] + s.q[i];
        interest[i] = std::log(s.oi[i] + 1);
        if (s.nz[i]) {
            a[i] = std::pow(s.zs[i] / s.nz[i], 2);
            b[i] = s.zz[i] / s.nz[i];
        }
        last[i] = i > 0 ? m[i - 1] : 0;
        last4[i] = i >= 4 ? sum[i] - sum[i - 4] : 0;
        lastSq[i] = last[i] * last[i];
        last4Sq[i] = last4[i] * last4[i];
    }
    vol = ewmMean(square, alphaOfHalflife(240), 72);
    for (double& x : vol) x = std::sqrt(x);
    const double slow = alphaOfHalflife(720);
    fade = ewmMean(square, slow, 240);
    fadeUp = ewmMean(up, slow, 240);
    fadeDown = ewmMean(down, slow, 240);
    fadeLast = ewmMean(lastSq, slow, 240);
    fadeLast4 = ewmMean(last4Sq, slow, 240);
    herd.assign(n, kNaN);
    fast.assign(n, kNaN);
    const Sums sa(a), sb(b);
    for (size_t i = 0; i < n; ++i) {
        herd[i] = sa.mean(i, 480, 100) / sb.mean(i, 480, 100);
        fast[i] = std::log(std::sqrt(over(sq2, i, 24) / 24) / vol[i]);
    }
    for (const Coin& k : mk.coins) {
        if (k.base == "BTC") {
            const Track t(k);
            btc = t.sum;
            btcVol = t.v;
            for (size_t i = 0; i < n; ++i) btc2[i + 1] = btc2[i] + t.z[i] * t.z[i];
        } else if (k.base == "ETH") {
            eth = Track(k).sum;
        }
    }
}

namespace {

// The premium index of a coin, a value every 4 hours.
struct Premium {
    Vec p;
    Sums sum, sq;
    explicit Premium(const Coin& k) : p(widened(k.premium)), sum(p), sq(p.size()) {
        for (size_t q = 0; q < p.size(); ++q) sq.put(q, p[q] * p[q]);
    }
    double mean(size_t q, size_t bars) const { return sum.mean(q, bars, static_cast<int>(std::max<size_t>(1, bars / 2))); }
};

// A coin's columns, and its readings from them. `from`: the first hour that will be asked for.
class Reader {
public:
    Reader(const Coin& coin, const Tide& tide, const Clock& days, const Vec& weights, size_t from);
    // All but what the other coins have to say: where a reading is compared with theirs, it holds what is compared.
    void at(size_t i, float* x) const;
    const Track& track() const { return t; }

private:
    static constexpr std::array<size_t, 4> kRanges = {24, 168, 720, 2160};
    const Coin& k;
    const Tide& w;
    const Clock& clock;
    const Track t;
    const size_t n, bars;
    const Vec high, low;
    const Premium premium;
    // By hour.
    Run away, square, busy, paid, flow, rises, traded, priced, with, moved, ups, downs, ranges, next, level, level2;
    Sums capped, place, own, rangeLog, rangeLog2, share;
    Twins sizes, changes, prices;
    Vec beta, worst, best, highest, lowLong, busyDay, busyWeek, biggest, sinceHigh, sinceHighMonth, sinceLowMonth, funded;
    std::vector<Range> range;
    std::unique_ptr<Range> closes, funding, interestMonth, interestLong, accountsMonth;
    Fading rise, fall, late1, late4;
    Vec oi, ls, value, usualValue, usualLs;
    // By 4-hour bar.
    Vec s, s0, day, premiumDay;  // its own moves in usual sizes; the same with 0 where there is none, and its sums over a day
    Sums s1, s2, s3, s4, goes;
    Run goesDay;
    Twins interestPrice, accountsPrice;
    Vec bestWeek, worstWeek, bestMonth, worstMonth;
    std::unique_ptr<Range> premiumRange;

    void base(size_t i, size_t q, float* x) const;
    void crowd(size_t i, float* x) const;
    void more(size_t i, size_t q, float* x) const;
    void more2(size_t i, size_t q, float* x) const;
    // The mean of its own moves at the same time of day (every 6 bars) or week (42), `times` times back, for the
    // `ahead` bars that follow.
    double same(size_t q, size_t every, size_t times, size_t ahead) const;
};

Reader::Reader(const Coin& coin, const Tide& tide, const Clock& days, const Vec& weights, size_t from)
    : k(coin), w(tide), clock(days), t(coin), n(t.n), bars(n / kBar), high(widened(coin.high)), low(widened(coin.low)), premium(coin),
      away(n), square(n), busy(n), paid(n), flow(n), rises(n), traded(n), priced(n), with(n), moved(n), ups(n), downs(n), ranges(n), next(n), level(n),
      level2(n), capped(n), place(n), own(n), rangeLog(n), rangeLog2(n), share(n), sizes(n), changes(n), prices(n), rise(n), fall(n), late1(n), late4(n),
      s(bars, kNaN), s0(bars, 0.0), day(bars, kNaN), premiumDay(bars, kNaN), s1(bars), s2(bars), s3(bars), s4(bars), goes(bars), goesDay(bars),
      interestPrice(bars), accountsPrice(bars) {
    Vec z(n, kNaN), q(n), size(n), rm(n);
    double lqWas = kNaN;
    for (size_t i = 0; i < n; ++i) {
        const double r = t.r[i], z0 = t.z[i], x = std::clamp(r, -0.2, 0.2), c = t.c[i], h = high[i], l = low[i], v = t.v[i];
        const bool live = ok(r), wide = h > l;
        if (i > 0) z[i] = r / t.v[i - 1];
        q[i] = std::isnan(k.turnover[i]) ? 0.0 : k.turnover[i] / kShare;
        size[i] = std::fabs(z0);
        rm[i] = r * w.m[i];
        away.put(i, size[i]);
        square.put(i, z0 * z0);
        capped.put(i, live ? x * x : kNaN);
        const double close = wide ? (2 * c - h - l) / (h - l) : kNaN;  // -1 at the hour's low, 1 at its high
        place.put(i, close);
        busy.put(i, q[i]);
        paid.put(i, std::isnan(k.funding[i]) ? 0.0 : k.funding[i]);
        flow.put(i, ok(close) ? close * q[i] : 0.0);
        rises.put(i, ((z0 > 0) - (z0 < 0)) * q[i]);
        const double typical = (h + l + c) / 3;
        priced.put(i, ok(typical) ? typical * q[i] : 0.0);
        traded.put(i, ok(c) ? q[i] : 0.0);
        with.put(i, z0 * w.m[i]);
        moved.put(i, z0 * q[i]);
        ups.put(i, z0 > 0 ? z0 * z0 : 0.0);
        downs.put(i, z0 < 0 ? z0 * z0 : 0.0);
        const double rg = live && wide ? std::log(h / l) : 0.0, lr = rg > 0 ? std::log(std::max(rg, 1e-5)) : kNaN;
        ranges.put(i, rg * rg);
        rangeLog.put(i, lr);
        rangeLog2.put(i, lr * lr);
        next.put(i, i > 0 ? z0 * t.z[i - 1] : 0.0);
        const double lq = std::log(q[i] + 1), lqLive = live ? lq : kNaN;
        level.put(i, lq);
        level2.put(i, lq * lq);
        sizes.put(i, live ? size[i] / v : kNaN, lqLive);
        changes.put(i, live ? std::clamp(z0 / v, -6.0, 6.0) : kNaN, lqLive - lqWas);
        prices.put(i, t.lc[i], lqLive);
        lqWas = lqLive;
        const double up = z0 * w.m[i];
        rise.put(i, w.m[i] > 0 ? up : 0.0, weights, w.fadeUp[i]);
        fall.put(i, w.m[i] < 0 ? up : 0.0, weights, w.fadeDown[i]);
    }
    // With the market: how much it moves with it, what is left, and whether that follows the market's hours before.
    beta = ewmMean(rm, alphaOfHalflife(720), 240);
    double sum = 0;
    static const double keep = std::pow(0.5, 1.0 / 720);
    for (size_t i = 0; i < n; ++i) {
        beta[i] /= w.fade[i];
        if (ok(beta[i])) beta[i] = std::clamp(beta[i], 0.0, 3.0);
        own.put(i, std::pow(t.r[i] - beta[i] * w.m[i], 2));
        sum = sum * keep + t.z[i] * w.m[i];
        const double be = i >= 239 ? finite(sum / weights[i] / w.fade[i]) : kNaN, rest = t.z[i] - (ok(be) ? be : 0.0) * w.m[i];
        late1.put(i, rest * w.last[i], weights, w.fadeLast[i]);
        late4.put(i, rest * w.last4[i], weights, w.fadeLast4[i]);
    }
    worst = extreme(z, 24, 12, 1, from);
    best = extreme(z, 24, 12, -1, from);
    for (const size_t hours : kRanges) {
        range.emplace_back(low, hours, static_cast<int>(hours / 2), from);
        range.back().hi = extreme(high, hours, static_cast<int>(hours / 2), -1, from);
    }
    closes = std::make_unique<Range>(t.c, 4320, 720, from);
    lowLong = extreme(low, 4320, 720, 1, from);
    highest.assign(n, k.top > 0 ? k.top : kNaN);
    for (size_t i = 0; i < n; ++i) highest[i] = std::fmax(i > 0 ? highest[i - 1] : highest[i], high[i]);
    sinceHigh = since(high, 4320, -1, from);
    sinceHighMonth = since(high, 720, -1, from);
    sinceLowMonth = since(low, 720, 1, from);
    busyDay = extreme(q, 24, 12, -1, from);
    busyWeek = extreme(q, 168, 84, -1, from);
    biggest = extreme(size, 720, 240, -1, from);
    funded.assign(n, kNaN);
    for (size_t i = 23; i < n; ++i) funded[i] = paid.over(i, 24) / 24 * 24;
    funding = std::make_unique<Range>(funded, 2160, 336, from);

    oi = late(k.interest);
    ls = late(k.accounts);
    value.resize(n);
    for (size_t i = 0; i < n; ++i) {
        value[i] = oi[i] + t.lc[i];
        share.put(i, value[i] - w.interest[i]);
    }
    usualValue = ewmMean(value, alphaOfHalflife(360), 100);
    usualLs = ewmMean(ls, alphaOfHalflife(240), 48);
    interestMonth = std::make_unique<Range>(oi, 720, 168, from);
    interestLong = std::make_unique<Range>(oi, 2160, 168, from);
    accountsMonth = std::make_unique<Range>(ls, 720, 168, from);

    const size_t fromBar = (from + 1) / kBar > 0 ? (from + 1) / kBar - 1 : 0;
    const auto step = [](double a, double b) { return ok(a - b) ? std::clamp(a - b, -0.5, 0.5) : kNaN; };
    for (size_t b = 0; b < bars; ++b) {
        const size_t end = b * kBar + kBar - 1;
        double sumOwn = 0;
        bool live = true;
        for (size_t i = end + 1 - kBar; i <= end; ++i) {
            live = live && ok(t.r[i]);
            sumOwn += ok(t.r[i]) ? t.r[i] - w.m[i] : 0.0;
        }
        const double x = live && ok(t.v[end]) ? std::clamp(sumOwn / std::max(t.v[end] * 2, 1e-6), -5.0, 5.0) : kNaN;
        s[b] = x;
        s0[b] = ok(x) ? x : 0.0;
        s1.put(b, x);
        s2.put(b, x * x);
        s3.put(b, x * x * x);
        s4.put(b, x * x * x * x);
        goes.put(b, b > 0 ? x * s[b - 1] : kNaN);
        if (b >= 5) {
            day[b] = 0;
            for (size_t j = b - 5; j <= b; ++j) day[b] += s0[j];
        }
        goesDay.put(b, b > 0 && ok(day[b - 1]) ? s0[b] * day[b - 1] : 0.0);
        premiumDay[b] = premium.mean(b, 6);
        const double priceStep = b > 0 ? step(t.lc[end], t.lc[end - kBar]) : kNaN;
        interestPrice.put(b, b > 0 ? step(oi[end], oi[end - kBar]) : kNaN, priceStep);
        accountsPrice.put(b, b > 0 ? step(ls[end], ls[end - kBar]) : kNaN, priceStep);
    }
    bestWeek = extreme(s, 42, 21, -1, fromBar);
    worstWeek = extreme(s, 42, 21, 1, fromBar);
    bestMonth = extreme(s, 180, 90, -1, fromBar);
    worstMonth = extreme(s, 180, 90, 1, fromBar);
    premiumRange = std::make_unique<Range>(premiumDay, 180, 40, fromBar);
}

double Reader::same(size_t q, size_t every, size_t times, size_t ahead) const {
    double sum = 0;
    size_t known = 0;
    for (size_t a = 1; a <= ahead; ++a)
        for (size_t j = 1; j <= times; ++j) {
            const size_t back = every * j - a;
            if (back > q || !ok(s[q - back])) continue;
            sum += s[q - back];
            ++known;
        }
    return known >= std::max<size_t>(2, times * ahead / 3) ? sum / static_cast<double>(known) * std::sqrt(static_cast<double>(times * ahead)) : kNaN;
}

void Reader::base(size_t i, size_t q, float* x) const {
    const size_t today = clock.day(i);
    size_t at = 0;
    const auto put = [&](double y) { x[at++] = static_cast<float>(y); };
    for (const size_t h : {1, 4, 12, 24, 72, 168, 336, 720, 1440}) {
        const double root = std::sqrt(static_cast<double>(h));
        const double move = ok(t.r[i + 1 - h]) ? t.total(i, h) : kNaN, market = Tide::over(w.sum, i, h), unit = t.v[i - h] * root;
        put(move / unit);
        if (h == 4 || h == 24 || h == 72 || h == 168 || h == 720) put((move - market) / unit);
        if (h == 4 || h == 24 || h == 168 || h == 720) put(market / (std::max(w.vol[i], 1e-4) * root));
    }
    put((std::log(low[i]) - t.lc[i - 1]) / t.v[i - 1]);
    put((std::log(high[i]) - t.lc[i - 1]) / t.v[i - 1]);
    put(worst[i]);
    put(best[i]);
    const auto much = [&](size_t h) { return std::log(std::max(busy.over(i, h) / static_cast<double>(h), 0.0) + 1); };
    put(much(1) - much(168));
    put(much(4) - much(168));
    put(much(24) - much(720));
    put(much(168) - much(1440));
    const auto rate = [&](size_t h) { return paid.over(i, h) / static_cast<double>(h) * 24; };
    put(rate(24));
    put(rate(168));
    put(rate(720));
    put(rate(24) - rate(168));
    put(premium.p[q]);
    put(premiumDay[q]);
    for (size_t r = 0; r < kRanges.size(); ++r) put((t.c[i] - range[r].lo[i]) / (range[r].hi[i] - range[r].lo[i]));
    const auto swing = [&](size_t h) { return std::sqrt(std::max(capped.mean(i, h, static_cast<int>(h / 2)), 0.0)); };
    put(std::log(swing(24) / t.v[i]));
    put(std::log(swing(168) / swing(1440)));
    put(std::log(t.v[i]));
    put(std::log(k.adv[today]));
    // Older than the data's own start counts from there, as in the fit (2020-01-01).
    put(std::log(static_cast<double>(clock.first + static_cast<long>(i) + 1) - std::max(k.listed, 1577836800.0) / 3600));
    put(beta[i]);
    const int live = capped.count(i, 720);
    put(std::sqrt(own.mean(i, 720, 360) / (live >= 360 ? square.over(i, 720) / live : kNaN)));
    const auto path = [&](size_t h) { return capped.count(i, h) >= static_cast<int>(h / 2) ? away.over(i, h) : kNaN; };
    put(t.total(i, 336) / path(336));
    put(t.total(i, 720) / path(720));
    put(place.mean(i, 120, 60));
    put(w.herd[i]);
    put(w.fast[i]);
    put(w.rising[i]);
    const long hour = clock.first + static_cast<long>(i) + 1;
    put(static_cast<double>(hour % 24));
    put(static_cast<double>((hour / 24 + 3) % 7));  // Monday is 0
}

void Reader::crowd(size_t i, float* x) const {
    size_t at = kInterest;
    const auto put = [&](double y) { x[at++] = static_cast<float>(finite(y)); };
    const auto more = [&](size_t h) { return oi[i] - oi[i - h]; };
    for (const size_t h : {1, 4, 12, 24, 72, 168, 720}) {
        put(more(h));
        if (h == 4 || h == 24 || h == 168) put(more(h));  // against the others'
    }
    for (const size_t h : {4, 24, 168}) put(more(h) * sign(t.lc[i] - t.lc[i - h]));
    put(value[i] - std::log(busy.over(i, 168) / 168 * 24 + 1) - std::log(kShare));  // both as Bybit counts them
    put(value[i] - usualValue[i]);
    put(ls[i]);
    put(ls[i]);
    put(ls[i] - usualLs[i]);
    for (const size_t h : {1, 4, 24, 72, 168}) put(ls[i] - ls[i - h]);
    put(ls[i]);
    put(more(24));
}

void Reader::more(size_t i, size_t q, float* x) const {
    size_t at = kMore;
    const auto put = [&](double y) { x[at++] = static_cast<float>(std::isfinite(y) ? std::clamp(y, -1e6, 1e6) : kNaN); };
    const double v = t.v[i];
    for (const size_t d : {5, 10, 20, 40}) put(same(q, 6, d, 1));
    for (const size_t d : {10, 40}) put(same(q, 6, d, 3));
    for (const size_t weeks : {4, 8}) {
        put(same(q, 42, weeks, 1));
        put(same(q, 42, weeks, 6));
    }
    const double p4 = premium.p[q], p24 = premiumDay[q], p168 = premium.mean(q, 42), p720 = premium.mean(q, 180), jumpy = spread(premium.sum, premium.sq, q, 180, 40);
    put(premium.mean(q, 18));
    put(p168);
    put(p720);
    put(p4 - p24);
    put(p24 - p168);
    put(p168 - p720);
    put((p4 - p720) / (jumpy + 1e-6));
    put(std::log(jumpy + 1e-6));
    ++at;  // the premium of bitcoin
    const auto skew = [&](size_t b) {
        const int c = s1.count(q, b);
        if (c < std::max<int>(3, static_cast<int>(b / 2))) return kNaN;
        const double N = c, a = s1.sum(q, b, 1) / N, B = s2.sum(q, b, 1) / N - a * a, C = s3.sum(q, b, 1) / N - a * a * a - 3 * a * B;
        return B > 1e-14 ? std::sqrt(N * (N - 1)) * C / ((N - 2) * B * std::sqrt(B)) : kNaN;
    };
    put(bestWeek[q]);
    put(worstWeek[q]);
    put(skew(42));
    put(bestMonth[q]);
    put(worstMonth[q]);
    put(skew(180));
    {
        const int c = s1.count(q, 180);
        const double N = c, a = s1.sum(q, 180, 1) / N, B = s2.sum(q, 180, 1) / N - a * a, C = s3.sum(q, 180, 1) / N - a * a * a - 3 * a * B;
        const double D = s4.sum(q, 180, 1) / N - a * a * a * a - 6 * B * a * a - 4 * C * a;
        put(c >= 90 && B > 1e-14 ? ((N * N - 1) * D / (B * B) - 3 * (N - 1) * (N - 1)) / ((N - 2) * (N - 3)) : kNaN);
    }
    for (const size_t b : {42, 180, 540}) put(goes.mean(q, b, static_cast<int>(b / 2)) / s2.mean(q, b, static_cast<int>(b / 2)));
    {
        const size_t from = std::max<size_t>(q + 1 >= 540 ? q + 1 - 540 : 0, 6);  // the sum over a day is known from the 6th bar on
        put(q + 1 >= from + 180 ? (goesDay.s[q + 1] - goesDay.s[from]) / static_cast<double>(q + 1 - from) : kNaN);
    }
    for (const size_t h : {4, 24, 168, 720}) {
        const double all = busy.over(i, h) + 1;
        put(flow.over(i, h) / all);
        put(rises.over(i, h) / all);
    }
    for (const size_t h : {24, 168, 720, 2160})
        put(std::log(t.c[i] / ((priced.over(i, h) + 1e-9) / (traded.over(i, h) + 1e-9))) / (v * std::sqrt(static_cast<double>(h))));
    const auto thin = [&](size_t h) { return std::log((away.over(i, h) + 1e-6) / (busy.over(i, h) + 1)); };
    put(thin(24) - thin(720));
    {
        const double a = level.over(i, 168) / 168, b = level2.over(i, 168) / 168 - a * a;
        put(std::sqrt(std::max(b * 168 / 167, 0.0)));
    }
    for (const size_t h : {2160, 4320}) put(i >= h && ok(t.r[i + 1 - h]) ? t.total(i, h) / (v * std::sqrt(static_cast<double>(h))) : kNaN);
    put(std::log(t.c[i] / highest[i]));
    put(std::log(t.c[i] / lowLong[i]));
    put(fall.out[i] - rise.out[i]);
    for (const size_t h : {72, 720}) put(with.over(i, h) / std::sqrt(square.over(i, h) * Tide::over(w.sq2, i, h) + 1e-12));
    at += 9;  // bitcoin, the coins and ether against it
    for (const size_t h : {24, 168}) put(t.total(i, h) / (v * std::sqrt(static_cast<double>(h))));  // for the spread of the coins
    at += 2;  // all turnover, the number of coins
}

void Reader::more2(size_t i, size_t q, float* x) const {
    size_t at = kMore2;
    const auto put = [&](double y) { x[at++] = static_cast<float>(std::isfinite(y) ? std::clamp(y, -1e6, 1e6) : kNaN); };
    const double v = t.v[i];
    put(closes->place(i, t.c[i]));
    put(sinceHigh[i]);
    put(sinceHighMonth[i]);
    put(sinceLowMonth[i]);
    put(x[col("turnover 1h/168h")]);  // against the others', like all that starts with "own" from here on
    put(x[col("turnover 4h/168h")]);
    put(x[col("turnover 24h/720h")]);
    for (const size_t h : {168, 720}) {
        put(sizes.value(i, h));
        put(changes.value(i, h));
        put(prices.value(i, h));
    }
    for (const size_t h : {24, 168}) {
        put((h == 24 ? busyDay : busyWeek)[i] / (busy.over(i, h) + 1));
        put(moved.over(i, h) / (busy.over(i, h) + 1) * std::sqrt(static_cast<double>(h)) / v);
    }
    put(std::log((away.over(i, 168) + 1e-6) / (busy.over(i, 168) + 1)));
    for (const size_t h : {24, 168, 720}) {
        const double up = ups.over(i, h), down = downs.over(i, h);
        put(0.5 * std::log((up + 1e-9) / (down + 1e-9)));
        put(0.5 * std::log((ranges.over(i, h) / 2.7726 + 1e-9) / (up + down + 1e-9)));
    }
    put(0.5 * std::log((ups.over(i, 4) + downs.over(i, 4) + 1e-9) / 4 / (v * v)));
    for (const size_t h : {168, 720}) put(spread(rangeLog, rangeLog2, i, h, static_cast<int>(h / 3)));
    put(std::log(range[0].hi[i] / range[0].lo[i]) / (v * std::sqrt(24.0)));
    put(biggest[i] / v);
    for (const size_t h : {168, 720}) put(next.over(i, h) / (square.over(i, h) + 1e-12));
    put(late1.out[i]);
    put(late1.out[i] * w.m[i] / v);
    put(late4.out[i]);
    put(late4.out[i] * Tide::over(w.sum, i, 4) / v);
    const auto rate = [&](size_t h) { return paid.over(i, h) / static_cast<double>(h) * 24; };
    for (const size_t h : {24, 168}) {
        put(rate(h));
        put(rate(h));
    }
    put(funding->place(i, funded[i]));
    put(rate(720) - rate(2160));
    put(premium.p[q]);
    put(premiumDay[q]);
    ++at;  // the premium of all coins
    put(premiumRange->place(q, premiumDay[q]));
    put(interestMonth->place(i, oi[i]));
    put(interestLong->place(i, oi[i]));
    put(oi[i] - oi[i - 336]);
    put(interestPrice.value(q, 42));
    put(interestPrice.value(q, 180));
    put(accountsMonth->place(i, ls[i]));
    put(ls[i] - ls[i - 720]);
    put(ls[i] - ls[i - 24]);
    put(accountsPrice.value(q, 180));
    put(value[i] - w.interest[i] - share.mean(i, 720, 168));
    at += 3;  // bitcoin
    for (const size_t h : {24, 168}) put(t.total(i, h) > 0);  // for the share of the coins that rose
}

void Reader::at(size_t i, float* x) const {
    const size_t q = (i + 1) / kBar - 1;  // the last closed bar
    base(i, q, x);
    std::fill(x + kField, x + kField + kPeers, static_cast<float>(kNaN));
    crowd(i, x);
    more(i, q, x);
    more2(i, q, x);
}

// ---- What the other coins have to say.

double middle(Vec& known) { return known.empty() ? kNaN : median(known); }

// Turns the columns of one hour that hold what is compared into the readings. premium4, premium24: the middle of all
// coins' premium when the last bar closed, and of its mean over a day; bitcoin: Bitcoin's own over a day.
void among(const std::vector<float*>& rows, const Tide& w, size_t i, double premium4, double premium24, double bitcoin) {
    Vec known;
    const auto of = [&](size_t c) {
        known.clear();
        for (const float* x : rows)
            if (ok(x[c])) known.push_back(x[c]);
        return middle(known);
    };
    const auto less = [&](size_t c, double m) {
        for (float* x : rows) x[c] = static_cast<float>(x[c] - m);
    };
    const auto all = [&](size_t c, double m) {
        for (float* x : rows) x[c] = static_cast<float>(m);
    };
    for (const size_t c : {col("own open interest 4h"), col("own open interest 24h"), col("own open interest 168h"), col("own accounts long"),
                           col("own turnover 1h/168h"), col("own turnover 4h/168h"), col("own turnover 24h/720h"), col("own open interest 336h"),
                           col("own accounts long 24h"), col("own funding 24h"), col("own funding 168h")})
        less(c, of(c));
    for (const size_t c : {col("all accounts long"), col("all open interest 24h"), col("all funding 24h"), col("all funding 168h")}) all(c, of(c));
    less(col("own premium 4h"), premium4);
    less(col("own premium 24h"), premium24);
    all(col("all premium 24h"), premium24);
    all(col("premium of bitcoin"), bitcoin);
    const double vb = w.btcVol.empty() ? kNaN : w.btcVol[i];
    const std::array<std::array<size_t, 2>, 4> beside = {{{4, col("bitcoin 4h")}, {24, col("bitcoin 24h")}, {168, col("bitcoin 168h")}, {720, col("bitcoin 720h")}}};
    for (const auto& [h, c] : beside) {
        const double unit = vb * std::sqrt(static_cast<double>(h)), b = Tide::over(w.btc, i, h);
        all(c, b / unit);
        all(c + 1, (Tide::over(w.sum, i, h) - b) / unit);
        if (h != 720) all(c + 2, (Tide::over(w.eth, i, h) - b) / unit);
    }
    all(col("bitcoin's volatility 24h/usual"), 0.5 * std::log(Tide::over(w.btc2, i, 24) / 24 / (vb * vb) + 1e-9));
    for (const size_t c : {col("spread of the coins 24h"), col("spread of the coins 168h")}) {
        double n = 0, s = 0, ss = 0;
        for (const float* x : rows)
            if (ok(x[c])) n += 1, s += x[c];
        for (const float* x : rows)
            if (ok(x[c])) ss += (x[c] - s / n) * (x[c] - s / n);
        all(c, n > 0 ? std::sqrt(ss / n) : kNaN);
    }
    all(col("all turnover 24h/720h"), std::log((Tide::over(w.turnover, i, 24) / 24 + 1) / (Tide::over(w.turnover, i, 720) / 720 + 1)));
    all(col("number of coins"), std::log(std::max(w.coins[i], 1.0)));
    for (const size_t c : {col("share rising 24h"), col("share rising 168h")}) {
        double s = 0;
        for (const float* x : rows) s += x[c];
        all(c, s / static_cast<double>(rows.size()));
    }
}

// ---- The coin against its peers (strategy/second.py): how much of its move the moves of all the others explain.

constexpr std::array<size_t, 7> kMoves = {1, 4, 12, 24, 72, 168, 720};
constexpr std::array<size_t, 3> kSaid = {0, 1, 3};  // of these, what the peers say: 1, 4 and 24 hours
constexpr double kFade = 180, kFloor = 0.08;        // bars to half the weight; least eigenvalue
constexpr size_t kLate = 6;                         // the last day is left out: a move is not judged by itself

struct Peer {
    std::vector<double> live, z;               // per bar: 1 when it traded; the move in usual sizes
    std::vector<std::array<double, 7>> moves;  // per hour asked for
    Peer(const Track& t, size_t from, size_t to) : live(t.n / kBar, 0.0), z(live.size(), 0.0), moves(to - from) {
        for (size_t b = 1; b < live.size(); ++b) {
            const size_t i = b * kBar + kBar - 1;
            const double x = (t.lc[i] - t.lc[i - kBar]) / (t.v[i - kBar] * 2);
            if (!std::isfinite(x)) continue;
            live[b] = 1;
            z[b] = std::clamp(x, -5.0, 5.0);
        }
        for (size_t i = from; i < to; ++i)
            for (size_t k = 0; k < kMoves.size(); ++k) {
                const double x = t.total(i, kMoves[k]) / (t.v[i - kMoves[k]] * std::sqrt(static_cast<double>(kMoves[k])));
                moves[i - from][k] = ok(x) ? std::clamp(x, -8.0, 8.0) : 0.0;
            }
    }
};

}  // namespace

Table readings(const Market& m, const Tide& tide, size_t from, size_t to, const std::atomic<bool>* cancel) {
    const Clock clock(m);
    const size_t N = m.coins.size(), H = to - from;
    Table out;
    out.from = from;
    out.hours.resize(H);
    out.seen.resize(N);
    const Vec weights = weighing(m.hours());
    std::vector<std::vector<size_t>> at(N);  // the hours it is looked at
    std::vector<std::unique_ptr<Peer>> peer(N);
    together(N, [&](size_t j) {
        const Coin& k = m.coins[j];
        if (std::none_of(k.member.begin() + static_cast<long>(clock.day(from)), k.member.begin() + static_cast<long>(clock.day(to - 1)) + 1, [](char x) { return x != 0; }))
            return;
        const Reader r(k, tide, clock, weights, from);
        for (size_t i = from; i < to; ++i)
            if (in(k.member, clock.day(i)) && ok(r.track().c[i])) at[j].push_back(i);
        if (at[j].empty()) return;
        out.seen[j].resize(at[j].size() * kReadings);
        for (size_t q = 0; q < at[j].size(); ++q) r.at(at[j][q], out.seen[j].data() + q * kReadings);
        peer[j] = std::make_unique<Peer>(r.track(), from, to);
    }, cancel);
    if (cancel && cancel->load()) return out;

    std::vector<std::vector<float*>> rows(H);
    for (size_t j = 0; j < N; ++j)
        for (size_t q = 0; q < at[j].size(); ++q) {
            out.hours[at[j][q] - from].coin.push_back(j);
            rows[at[j][q] - from].push_back(out.seen[j].data() + q * kReadings);
        }
    // The premium of all coins looked at as a bar closed, and Bitcoin's.
    const size_t bar0 = (from + 1) / kBar - 1, bar1 = to / kBar;
    std::vector<std::array<double, 3>> premium(bar1 - bar0, {kNaN, kNaN, kNaN});
    std::vector<std::array<Vec, 2>> known(bar1 - bar0);
    for (const Coin& k : m.coins) {
        const bool btc = k.base == "BTC";
        const size_t a = bar0 >= 5 ? bar0 - 5 : 0;
        Sums p(Vec(k.premium.begin() + static_cast<long>(a), k.premium.begin() + static_cast<long>(bar1)));
        const Vec c = std::any_of(k.member.begin(), k.member.end(), [](char x) { return x != 0; }) ? closes(k, 6) : Vec();
        for (size_t b = bar0; b < bar1; ++b) {
            const size_t end = b * kBar + kBar - 1;
            const double day = p.mean(b - a, 6, 3);
            if (btc) premium[b - bar0][2] = day;
            if (!in(k.member, clock.day(end)) || !ok(c[end])) continue;
            if (ok(k.premium[b])) known[b - bar0][0].push_back(k.premium[b]);
            if (ok(day)) known[b - bar0][1].push_back(day);
        }
    }
    for (size_t b = 0; b < known.size(); ++b)
        for (size_t z = 0; z < 2; ++z) premium[b][z] = middle(known[b][z]);
    together(H, [&](size_t h) {
        const auto& p = premium[(from + h + 1) / kBar - 1 - bar0];
        among(rows[h], tide, from + h, p[0], p[1], p[2]);
    }, cancel);
    if (m.barOpen() && to == m.hours() && H > 1) {  // of the premium index the last hour sees what the one before it saw
        std::vector<const float*> before(N, nullptr);
        for (size_t q = 0; q < rows[H - 2].size(); ++q) before[out.hours[H - 2].coin[q]] = rows[H - 2][q];
        for (size_t c = 0; c < kReadings; ++c) {
            if (!std::strstr(kNames[c], "premium")) continue;
            for (size_t q = 0; q < rows[H - 1].size(); ++q) {
                const float* x = before[out.hours[H - 1].coin[q]];
                rows[H - 1][q][c] = x ? x[c] : static_cast<float>(kNaN);
            }
        }
    }

    // What the peers explain. Hours that share the last closed bar and the coins share the work.
    std::vector<const Peer*> peers;
    std::vector<size_t> place(N, 0);  // of a coin among them
    for (size_t j = 0; j < N; ++j)
        if (peer[j]) {
            place[j] = peers.size();
            peers.push_back(peer[j].get());
        }
    Pairs pairs(peers.size(), kFade);
    size_t bar = 0;
    std::vector<double> z(peers.size()), live(peers.size());
    struct Job {
        std::vector<size_t> hours;
        Vec c;
    };
    std::vector<Job> jobs;
    const auto work = [&] {
        together(jobs.size(), [&](size_t q) {
            Job& job = jobs[q];
            const auto& coins = out.hours[job.hours.front()].coin;
            const size_t n = coins.size();
            const Mended fit(std::move(job.c), n, kFloor);
            Vec share = fit.inverseDiagonal();  // of a coin's movement that the others do not explain
            for (double& x : share) x = 1 / std::sqrt(x);
            Vec x(n);
            for (const size_t h : job.hours) {
                for (size_t k = 0; k < kMoves.size(); ++k) {
                    for (size_t i = 0; i < n; ++i) x[i] = peers[place[coins[i]]]->moves[h][k];
                    const Vec beyond = fit.inverseTimes(x);
                    for (size_t i = 0; i < n; ++i) {
                        rows[h][i][kField + k] = static_cast<float>(beyond[i] * share[i]);
                        for (size_t a = 0; a < kSaid.size(); ++a)
                            if (kSaid[a] == k) rows[h][i][kField + kMoves.size() + a] = static_cast<float>(x[i] - beyond[i] * share[i] * share[i]);
                    }
                }
                for (size_t i = 0; i < n; ++i) rows[h][i][kField + kPeers - 1] = static_cast<float>(share[i]);
            }
        }, cancel);
        jobs.clear();
    };
    for (size_t h = 0; h < H && !(cancel && cancel->load()); ++h) {
        const auto& coins = out.hours[h].coin;
        if (coins.size() < 5) continue;
        const size_t closed = (from + h + 1) / kBar;
        if (!jobs.empty() && (from + jobs.back().hours.back() + 1) / kBar == closed && out.hours[jobs.back().hours.front()].coin == coins) {
            jobs.back().hours.push_back(h);
            continue;
        }
        if (jobs.size() >= 8) work();
        for (; bar + kLate < closed; ++bar) {
            for (size_t p = 0; p < peers.size(); ++p) {
                z[p] = peers[p]->z[bar];
                live[p] = peers[p]->live[bar];
            }
            pairs.add(z.data(), live.data());
        }
        std::vector<size_t> act;
        for (const size_t j : coins) act.push_back(place[j]);
        jobs.push_back({{h}, correlations(pairs, act)});
    }
    work();
    for (size_t h = 0; h < H; ++h) out.hours[h].row.assign(rows[h].begin(), rows[h].end());
    return out;
}

}  // namespace parts
}  // namespace cw::learned
