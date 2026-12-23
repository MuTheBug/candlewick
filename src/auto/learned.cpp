#include "auto/learned.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <thread>

#include "auto/series.hpp"
#include "core/util.hpp"

namespace cw::learned {

namespace {

using namespace series;

#include "auto/learned_model.inc"
#include "auto/learned_plain.inc"
#include "auto/learned_second.inc"

constexpr size_t kN = static_cast<size_t>(kHours);
constexpr size_t kBars = kN / kBar;                             // 4-hour bars
constexpr size_t kRows = static_cast<size_t>(kReplay) + 1;      // decisions worked out: the last one is now
constexpr size_t kFirst = kBars - kRows;                        // the first of them, as a bar
constexpr double kHour = 3600, kPerDay = 24.0 / kBar;
constexpr double kFee = 5.5e-4, kHurdle = 0.7, kRisk = 20;      // as tested: strategy/rounds/y2.py
constexpr double kBook = 0.5;                                   // the daily book's share
// Open interest and accounts still look like the numbers learned from (strategy/learn2.py, looks): so far outside the
// quarters since 2022, this much of them known, the forecasts this much alike, this many inputs odd.
constexpr double kSlack = 0.5, kWidth = 1.5, kKnown = 0.8, kAlike = 0.7;
constexpr int kOdd = 1;

// The inputs in the order the models were fitted on (strategy/relearn.py, strategy/second.py, strategy/rounds/w4.py).
constexpr std::array<const char*, kInputs2> kNames = {
    "move 1h", "move 4h", "own 4h", "market 4h", "move 12h", "move 24h", "own 24h", "market 24h", "move 72h", "own 72h",
    "move 168h", "own 168h", "market 168h", "move 336h", "move 720h", "own 720h", "market 720h", "move 1440h", "low", "high",
    "worst hour of 24", "best hour of 24", "turnover 1h/168h", "turnover 4h/168h", "turnover 24h/720h", "turnover 168h/1440h",
    "funding 24h", "funding 168h", "funding 720h", "funding 24h less 168h", "premium 4h", "premium 24h", "place in range 24h",
    "place in range 168h", "place in range 720h", "place in range 2160h", "volatility 24h/usual", "volatility 168h/1440h",
    "volatility", "turnover", "age", "beta", "share of own movement", "steadiness 336h", "steadiness 720h", "closes high 120h",
    "herd", "market volatility", "share rising 720h", "hour", "weekday",
    "beyond peers 1h", "beyond peers 4h", "beyond peers 12h", "beyond peers 24h", "beyond peers 72h", "beyond peers 168h",
    "beyond peers 720h", "peers say 1h", "peers say 4h", "peers say 24h", "share beyond peers",
    "open interest 1h", "open interest 4h", "own open interest 4h", "open interest 12h", "open interest 24h", "own open interest 24h",
    "open interest 72h", "open interest 168h", "own open interest 168h", "open interest 720h", "open interest with the move 4h",
    "open interest with the move 24h", "open interest with the move 168h", "open interest in days of turnover",
    "open interest against usual", "accounts long", "own accounts long", "accounts long against usual", "accounts long 1h",
    "accounts long 4h", "accounts long 24h", "accounts long 72h", "accounts long 168h", "all accounts long", "all open interest 24h"};

// The numbers of a model file, one after the other.
struct Numbers {
    const std::string& b;
    size_t at, end;
    bool fine = true;
    template <class T>
    T get() {
        T v{};
        if (!fine || end - at < sizeof v) {
            fine = false;
            return v;
        }
        std::memcpy(&v, b.data() + at, sizeof v);
        at += sizeof v;
        return v;
    }
    std::vector<float> floats(size_t n) {
        std::vector<float> v;
        if (!fine || (end - at) / sizeof(float) < n) {
            fine = false;
            return v;
        }
        v.resize(n);
        std::memcpy(v.data(), b.data() + at, n * sizeof(float));
        at += n * sizeof(float);
        return v;
    }
    // The names of the inputs it was made for are these.
    bool madeFor(size_t inputs) {
        for (size_t i = 0; i < inputs; ++i) {
            const size_t n = get<uint8_t>();
            if (!fine || end - at < n || b.compare(at, n, kNames[i]) != 0 || std::strlen(kNames[i]) != n) return false;
            at += n;
        }
        return true;
    }
};

uint32_t crc32(const char* p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) {
        c ^= static_cast<uint8_t>(p[i]);
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

// Running sums of a column and how many of its values are known.
struct Sums {
    Vec s;
    std::vector<int> n;
    explicit Sums(const Vec& x) : s(x.size() + 1, 0.0), n(x.size() + 1, 0) {
        for (size_t i = 0; i < x.size(); ++i) {
            const bool has = ok(x[i]);
            s[i + 1] = s[i] + (has ? x[i] : 0.0);
            n[i + 1] = n[i] + has;
        }
    }
    // Over the last k values up to i; NaN with fewer than `need` known.
    double sum(size_t i, size_t k, int need) const {
        const size_t a = i + 1 >= k ? i + 1 - k : 0;
        return n[i + 1] - n[a] >= std::max(need, 1) ? s[i + 1] - s[a] : kNaN;
    }
    double mean(size_t i, size_t k, int need) const {
        const size_t a = i + 1 >= k ? i + 1 - k : 0;
        return sum(i, k, need) / (n[i + 1] - n[a]);
    }
};

// The lowest of the last k values (sign 1) or the highest (sign -1), with at least `need` known.
Vec extreme(const Vec& x, size_t k, int need, double sign) {
    Vec out(x.size(), kNaN);
    std::vector<size_t> q(x.size());
    size_t head = 0, tail = 0;
    int known = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        if (i >= k && ok(x[i - k])) --known;
        while (head < tail && q[head] + k <= i) ++head;
        if (ok(x[i])) {
            ++known;
            while (head < tail && sign * x[q[tail - 1]] >= sign * x[i]) --tail;
            q[tail++] = i;
        }
        if (known >= need && head < tail) out[i] = x[q[head]];
    }
    return out;
}

Vec wide(const std::vector<float>& x) { return Vec(x.begin(), x.end()); }

// A coin's hours: closes (a gap of up to 6 hours filled), log returns and hourly volatility.
struct Track {
    Vec c, lc, r, v, cr;  // cr: running sum of the returns
    explicit Track(const Coin& k) : c(kN, kNaN), lc(kN), r(kN, kNaN), cr(kN + 1, 0.0) {
        double last = kNaN;
        int gap = 0;
        for (size_t i = 0; i < kN; ++i) {
            const double x = k.close[i];
            if (ok(x)) {
                last = x;
                gap = 0;
            } else {
                ++gap;
            }
            c[i] = gap <= 6 ? last : kNaN;
            lc[i] = std::log(c[i]);
        }
        Vec sq(kN, kNaN);
        for (size_t i = 0; i < kN; ++i) {
            if (i > 0) r[i] = lc[i] - lc[i - 1];
            const double x = std::clamp(r[i], -0.2, 0.2);
            if (ok(r[i])) sq[i] = x * x;
            cr[i + 1] = cr[i] + (ok(r[i]) ? r[i] : 0.0);
        }
        v = ewmMean(sq, alphaOfHalflife(240), 72);
        for (double& x : v) x = ok(x) ? std::max(std::sqrt(x), 1e-3) : kNaN;
    }
    double total(size_t i, size_t k) const { return cr[i + 1] - cr[i + 1 - k]; }
};

long hourNumber(double t) { return static_cast<long>(std::floor(t / kHour + 0.5)); }

struct Clock {
    long first;  // number of the first hour since 1970
    explicit Clock(const Market& m) : first(hourNumber(m.at) - kHours) {}
    size_t day(size_t i) const { return static_cast<size_t>((first + static_cast<long>(i)) / 24 - first / 24); }
};

bool in(const std::vector<char>& member, size_t day) { return day < member.size() && member[day]; }

// What the coins of a universe do together, hour by hour: the kTop (the first engine's market) or the kWide (the second's).
struct Tide {
    Vec m, sum, vol, sq, base, herd, fast, rising;
    Vec rs, zs, zz, up;  // while the coins are counted
    std::vector<int> nr, nz, nu;
    Tide()
        : m(kN, 0.0), sum(kN + 1, 0.0), sq(kN), herd(kN), fast(kN), rising(kN), rs(kN, 0.0), zs(kN, 0.0), zz(kN, 0.0), up(kN, 0.0),
          nr(kN, 0), nz(kN, 0), nu(kN, 0) {}
    void add(const Track& t, const std::vector<char>& member, const Clock& clock) {
        for (size_t i = 0; i < kN; ++i) {
            if (!in(member, clock.day(i)) || !ok(t.c[i])) continue;
            ++nu[i];
            if (i >= 719 && t.total(i, 720) > 0) ++up[i];
            if (!ok(t.r[i])) continue;
            rs[i] += t.r[i];
            ++nr[i];
            const double z = i > 0 ? t.r[i] / t.v[i - 1] : kNaN;
            if (!ok(z)) continue;
            const double y = std::clamp(z, -5.0, 5.0);
            zs[i] += y;
            zz[i] += y * y;
            ++nz[i];
        }
    }
    void finish() {
        Vec a(kN, kNaN), b(kN, kNaN);
        for (size_t i = 0; i < kN; ++i) {
            if (nr[i]) m[i] = rs[i] / nr[i];
            sum[i + 1] = sum[i] + m[i];
            sq[i] = m[i] * m[i];
            rising[i] = nu[i] ? up[i] / nu[i] : kNaN;
            if (nz[i]) {
                a[i] = std::pow(zs[i] / nz[i], 2);
                b[i] = zz[i] / nz[i];
            }
        }
        vol = ewmMean(sq, alphaOfHalflife(240), 72);
        for (double& x : vol) x = std::sqrt(x);
        base = ewmMean(sq, alphaOfHalflife(720), 240);
        const Sums sa(a), sb(b), ss(sq);
        for (size_t i = 0; i < kN; ++i) {
            herd[i] = sa.mean(i, 480, 100) / sb.mean(i, 480, 100);
            fast[i] = std::log(std::sqrt(ss.mean(i, 24, 24)) / vol[i]);
        }
    }
    double total(size_t i, size_t k) const { return sum[i + 1] - sum[i + 1 - k]; }
};
struct Tides {
    Tide top, wide;
    Tides(const Market& mk, const Clock& clock) {
        const auto any = [](const std::vector<char>& x) { return std::any_of(x.begin(), x.end(), [](char y) { return y != 0; }); };
        for (const Coin& k : mk.coins) {
            if (!any(k.member) && !any(k.wide)) continue;
            const Track t(k);
            top.add(t, k.member, clock);
            wide.add(t, k.wide, clock);
        }
        top.finish();
        wide.finish();
    }
};

// What the inputs need of a coin alone.
struct Alone {
    static constexpr std::array<size_t, 4> kRanges = {24, 168, 720, 2160};
    const Coin& k;
    const Track& t;
    const Vec high, low, premium;
    Vec worst, best;
    std::array<Vec, 4> lo, hi;
    std::vector<Sums> sums;
    enum { Away, Square, Raw, Place, Turnover, Funding, Premium };
    Alone(const Coin& coin, const Track& track) : k(coin), t(track), high(wide(coin.high)), low(wide(coin.low)), premium(wide(coin.premium)) {
        Vec z(kN, kNaN), away(kN), sq(kN, kNaN), raw(kN), place(kN), turnover(kN), funding(kN);
        for (size_t i = 0; i < kN; ++i) {
            const double r = t.r[i], x = std::clamp(r, -0.2, 0.2);
            if (i > 0) z[i] = r / t.v[i - 1];
            away[i] = std::fabs(r);
            if (ok(r)) sq[i] = x * x;
            raw[i] = r * r;
            place[i] = high[i] > low[i] ? (2 * t.c[i] - high[i] - low[i]) / (high[i] - low[i]) : kNaN;
            turnover[i] = std::isnan(k.turnover[i]) ? 0.0 : k.turnover[i];
            funding[i] = std::isnan(k.funding[i]) ? 0.0 : k.funding[i];
        }
        worst = extreme(z, 24, 12, 1);
        best = extreme(z, 24, 12, -1);
        for (size_t q = 0; q < kRanges.size(); ++q) {
            lo[q] = extreme(low, kRanges[q], static_cast<int>(kRanges[q] / 2), 1);
            hi[q] = extreme(high, kRanges[q], static_cast<int>(kRanges[q] / 2), -1);
        }
        for (const Vec* x : std::initializer_list<const Vec*>{&away, &sq, &raw, &place, &turnover, &funding, &premium}) sums.emplace_back(*x);
    }
};
// And of the coin in its market.
struct Among {
    Vec beta;
    std::unique_ptr<Sums> own;
    Among(const Track& t, const Tide& tide) {
        Vec rm(kN), x(kN, kNaN);
        for (size_t i = 0; i < kN; ++i) rm[i] = t.r[i] * tide.m[i];
        beta = ewmMean(rm, alphaOfHalflife(720), 240);
        for (size_t i = 0; i < kN; ++i) {
            beta[i] /= tide.base[i];
            if (ok(beta[i])) beta[i] = std::clamp(beta[i], 0.0, 3.0);
            x[i] = std::pow(t.r[i] - beta[i] * tide.m[i], 2);
        }
        own = std::make_unique<Sums>(x);
    }
};

// The first kInputs inputs of a coin at decision g.
void inputsAt(const Alone& a, const Among& w, const Tide& tide, const Clock& clock, size_t g, float* x) {
    const Coin& k = a.k;
    const Track& t = a.t;
    const size_t bar = kFirst + g, i = bar * kBar + 3, day = clock.day(i);
    size_t at = 0;
    auto put = [&](double y) { x[at++] = static_cast<float>(y); };
    for (const size_t n : {1, 4, 12, 24, 72, 168, 336, 720, 1440}) {
        const double root = std::sqrt(static_cast<double>(n));
        const double move = ok(t.r[i + 1 - n]) ? t.total(i, n) : kNaN, together = tide.total(i, n), unit = t.v[i - n] * root;
        put(move / unit);
        if (n == 4 || n == 24 || n == 72 || n == 168 || n == 720) put((move - together) / unit);
        if (n == 4 || n == 24 || n == 168 || n == 720) put(together / (std::max(tide.vol[i], 1e-4) * root));
    }
    put((std::log(a.low[i]) - t.lc[i - 1]) / t.v[i - 1]);
    put((std::log(a.high[i]) - t.lc[i - 1]) / t.v[i - 1]);
    put(a.worst[i]);
    put(a.best[i]);
    auto busy = [&](size_t n) { return std::log(std::max(a.sums[Alone::Turnover].mean(i, n, 1), 0.0) + 1); };
    put(busy(1) - busy(168));
    put(busy(4) - busy(168));
    put(busy(24) - busy(720));
    put(busy(168) - busy(1440));
    auto paid = [&](size_t n) { return a.sums[Alone::Funding].sum(i, n, 1) / static_cast<double>(n) * 24; };
    put(paid(24));
    put(paid(168));
    put(paid(720));
    put(paid(24) - paid(168));
    put(a.premium[bar]);
    put(a.sums[Alone::Premium].mean(bar, 6, 3));
    for (size_t q = 0; q < Alone::kRanges.size(); ++q) put((t.c[i] - a.lo[q][i]) / (a.hi[q][i] - a.lo[q][i]));
    auto swing = [&](size_t n) { return std::sqrt(std::max(a.sums[Alone::Square].mean(i, n, static_cast<int>(n / 2)), 0.0)); };
    put(std::log(swing(24) / t.v[i]));
    put(std::log(swing(168) / swing(1440)));
    put(std::log(t.v[i]));
    put(std::log(k.adv[day]));
    // Older than the data's own start counts from there, as in the fit (2020-01-01).
    put(std::log(static_cast<double>(clock.first + static_cast<long>(i) + 1) - std::max(k.listed, 1577836800.0) / kHour));
    put(w.beta[i]);
    put(std::sqrt(w.own->mean(i, 720, 360) / a.sums[Alone::Raw].mean(i, 720, 360)));
    put(t.total(i, 336) / a.sums[Alone::Away].sum(i, 336, 168));
    put(t.total(i, 720) / a.sums[Alone::Away].sum(i, 720, 360));
    put(a.sums[Alone::Place].mean(i, 120, 60));
    put(tide.herd[i]);
    put(tide.fast[i]);
    put(tide.rising[i]);
    const long hour = clock.first + static_cast<long>(i) + 1;
    put(static_cast<double>(hour % 24));
    put(static_cast<double>((hour / 24 + 3) % 7));  // Monday is 0
}

// ---- The coin against its peers (strategy/second.py): how much of its move the moves of all the others explain.

constexpr std::array<size_t, 7> kMoves = {1, 4, 12, 24, 72, 168, 720};
constexpr std::array<size_t, 3> kSaid = {0, 1, 3};  // of these, what the peers say: 1, 4 and 24 hours
constexpr double kFade = 180, kShrink = 0.4, kFloor = 0.08;  // bars to half the weight; share of one common movement; least eigenvalue
constexpr size_t kLate = 6;                                  // the last day is left out: a move is not judged by itself

struct Peer {
    std::vector<char> live;                       // per bar
    std::vector<double> z;                        // per bar: the move in usual sizes
    std::vector<std::array<double, 7>> moves;     // per decision
    explicit Peer(const Track& t) : live(kBars, 0), z(kBars, 0.0), moves(kRows) {
        for (size_t b = 1; b < kBars; ++b) {
            const size_t i = b * kBar + 3;
            const double x = (t.lc[i] - t.lc[i - kBar]) / (t.v[i - kBar] * 2);
            live[b] = std::isfinite(x);
            if (live[b]) z[b] = std::clamp(x, -5.0, 5.0);
        }
        for (size_t g = 0; g < kRows; ++g) {
            const size_t i = (kFirst + g) * kBar + 3;
            for (size_t q = 0; q < kMoves.size(); ++q) {
                const double x = t.total(i, kMoves[q]) / (t.v[i - kMoves[q]] * std::sqrt(static_cast<double>(kMoves[q])));
                moves[g][q] = ok(x) ? std::clamp(x, -8.0, 8.0) : 0.0;
            }
        }
    }
};

// Sums of products of the coins' moves, and how much they weigh, fading.
struct Pairs {
    size_t n;
    Vec s, w;  // the lower triangle, row by row
    explicit Pairs(size_t coins) : n(coins), s(coins * (coins + 1) / 2, 0.0), w(s.size(), 0.0) {}
    void add(const std::vector<Peer>& peers, size_t bar) {
        static const double keep = std::pow(0.5, 1 / kFade);
        std::vector<double> z(n), l(n);
        for (size_t i = 0; i < n; ++i) {
            z[i] = peers[i].z[bar];
            l[i] = peers[i].live[bar];
        }
        size_t at = 0;
        for (size_t i = 0; i < n; ++i) {
            double *ps = s.data() + at, *pw = w.data() + at;
            const double zi = z[i], li = l[i];
            for (size_t j = 0; j <= i; ++j) {
                ps[j] = ps[j] * keep + zi * z[j];
                pw[j] = pw[j] * keep + li * l[j];
            }
            at += i + 1;
        }
    }
    double sum(size_t i, size_t j) const { return i >= j ? s[i * (i + 1) / 2 + j] : s[j * (j + 1) / 2 + i]; }
    double weight(size_t i, size_t j) const { return i >= j ? w[i * (i + 1) / 2 + j] : w[j * (j + 1) / 2 + i]; }
};

// Correlations between the coins of `act`, part of the way towards one common movement. Column by column.
Vec correlations(const Pairs& p, const std::vector<size_t>& act) {
    const size_t n = act.size();
    Vec c(n * n, 1.0), b(n, 0.0);
    std::vector<char> known(n * n, 0);
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < i; ++j) {
            const double w = p.weight(act[i], act[j]);
            if (!(w > 30)) continue;
            const double d = std::sqrt(p.sum(act[i], act[i]) / std::max(p.weight(act[i], act[i]), 1e-9) * p.sum(act[j], act[j]) /
                                       std::max(p.weight(act[j], act[j]), 1e-9));
            if (!(d > 0)) continue;
            c[i * n + j] = c[j * n + i] = std::clamp(p.sum(act[i], act[j]) / w / d, -0.95, 0.98);
            known[i * n + j] = known[j * n + i] = 1;
        }
    double total = 0;
    int counted = 0;
    for (size_t i = 0; i < n; ++i) {
        double u = 0;
        int v = 0;
        for (size_t j = 0; j < n; ++j)
            if (known[i * n + j]) {
                u += c[i * n + j];
                ++v;
            }
        b[i] = v ? u / v : 0.5;
        if (v) {
            total += b[i];
            ++counted;
        }
    }
    const double m = std::sqrt(std::max(total / std::max(counted, 1), 0.01));
    for (double& x : b) x = std::clamp(x / m, 0.05, 0.97);
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < n; ++j) {
            if (i == j) continue;
            const double one = b[i] * b[j];
            double& x = c[i * n + j];
            x = known[i * n + j] ? (1 - kShrink) * x + kShrink * one : one;
        }
    return c;
}

// Eigenvalues (d) and eigenvectors (the columns of v) of a symmetric matrix, stored column by column: Householder's
// reduction and the QL method, as in EISPACK's tred2 and tql2.
void eigen(size_t n, Vec& v, Vec& d) {
    d.assign(n, 0.0);
    Vec e(n, 0.0);
    const auto col = [&](size_t j) { return v.data() + j * n; };
    for (size_t j = 0; j < n; ++j) d[j] = col(j)[n - 1];
    for (size_t i = n - 1; i > 0; --i) {
        double scale = 0, h = 0;
        for (size_t k = 0; k < i; ++k) scale += std::fabs(d[k]);
        if (scale == 0) {
            e[i] = d[i - 1];
            for (size_t j = 0; j < i; ++j) {
                d[j] = col(j)[i - 1];
                col(j)[i] = 0;
                col(i)[j] = 0;
            }
        } else {
            for (size_t k = 0; k < i; ++k) {
                d[k] /= scale;
                h += d[k] * d[k];
            }
            double f = d[i - 1], g = f > 0 ? -std::sqrt(h) : std::sqrt(h);
            e[i] = scale * g;
            h -= f * g;
            d[i - 1] = f - g;
            for (size_t j = 0; j < i; ++j) e[j] = 0;
            for (size_t j = 0; j < i; ++j) {
                f = d[j];
                double* vj = col(j);
                col(i)[j] = f;
                g = e[j] + vj[j] * f;
                for (size_t k = j + 1; k < i; ++k) {
                    g += vj[k] * d[k];
                    e[k] += vj[k] * f;
                }
                e[j] = g;
            }
            f = 0;
            for (size_t j = 0; j < i; ++j) {
                e[j] /= h;
                f += e[j] * d[j];
            }
            const double hh = f / (h + h);
            for (size_t j = 0; j < i; ++j) e[j] -= hh * d[j];
            for (size_t j = 0; j < i; ++j) {
                f = d[j];
                g = e[j];
                double* vj = col(j);
                for (size_t k = j; k < i; ++k) vj[k] -= f * e[k] + g * d[k];
                d[j] = vj[i - 1];
                vj[i] = 0;
            }
        }
        d[i] = h;
    }
    for (size_t i = 0; i + 1 < n; ++i) {
        col(i)[n - 1] = col(i)[i];
        col(i)[i] = 1;
        const double h = d[i + 1];
        double* vi = col(i + 1);
        if (h != 0) {
            for (size_t k = 0; k <= i; ++k) d[k] = vi[k] / h;
            for (size_t j = 0; j <= i; ++j) {
                double g = 0;
                double* vj = col(j);
                for (size_t k = 0; k <= i; ++k) g += vi[k] * vj[k];
                for (size_t k = 0; k <= i; ++k) vj[k] -= g * d[k];
            }
        }
        for (size_t k = 0; k <= i; ++k) vi[k] = 0;
    }
    for (size_t j = 0; j < n; ++j) {
        d[j] = col(j)[n - 1];
        col(j)[n - 1] = 0;
    }
    col(n - 1)[n - 1] = 1;
    e[0] = 0;

    for (size_t i = 1; i < n; ++i) e[i - 1] = e[i];
    e[n - 1] = 0;
    double f = 0, tst1 = 0;
    const double eps = std::pow(2.0, -52);
    for (size_t l = 0; l < n; ++l) {
        tst1 = std::max(tst1, std::fabs(d[l]) + std::fabs(e[l]));
        size_t m = l;
        while (m < n - 1 && std::fabs(e[m]) > eps * tst1) ++m;
        if (m > l) {
            for (int tries = 0; tries < 60; ++tries) {
                double g = d[l], p = (d[l + 1] - g) / (2 * e[l]), r = std::hypot(p, 1.0);
                if (p < 0) r = -r;
                d[l] = e[l] / (p + r);
                d[l + 1] = e[l] * (p + r);
                const double dl1 = d[l + 1];
                double h = g - d[l];
                for (size_t i = l + 2; i < n; ++i) d[i] -= h;
                f += h;
                p = d[m];
                double c = 1, c2 = 1, c3 = 1, s = 0, s2 = 0;
                const double el1 = e[l + 1];
                for (size_t i = m; i-- > l;) {
                    c3 = c2;
                    c2 = c;
                    s2 = s;
                    g = c * e[i];
                    h = c * p;
                    r = std::hypot(p, e[i]);
                    e[i + 1] = s * r;
                    s = e[i] / r;
                    c = p / r;
                    p = c * d[i] - s * g;
                    d[i + 1] = h + s * (c * g + s * d[i]);
                    double *a = col(i), *b = col(i + 1);
                    for (size_t k = 0; k < n; ++k) {
                        const double x = b[k];
                        b[k] = s * a[k] + c * x;
                        a[k] = c * a[k] - s * x;
                    }
                }
                p = -s * s2 * c3 * el1 * e[l] / dl1;
                e[l] = s * p;
                d[l] = c * p;
                if (!(std::fabs(e[l]) > eps * tst1)) break;
            }
        }
        d[l] += f;
        e[l] = 0;
    }
}

// The last kPeers inputs of the coins `act` at decision g, into the rows.
void peersAt(const std::vector<Peer>& peers, const Pairs& pairs, const std::vector<size_t>& act, size_t g, const std::vector<float*>& rows) {
    const size_t n = act.size();
    // Correlations estimated pair by pair need not fit together: mended (no eigenvalue under the floor, ones on the
    // diagonal again), then inverted.
    Vec v = correlations(pairs, act), d;
    eigen(n, v, d);
    Vec size(n, 0.0), own(n, 0.0);  // of the mended matrix and of its inverse: the diagonals
    for (size_t q = 0; q < n; ++q) {
        const double l = std::max(d[q], kFloor);
        const double* x = v.data() + q * n;
        for (size_t i = 0; i < n; ++i) {
            size[i] += x[i] * x[i] * l;
            own[i] += x[i] * x[i] / l;
        }
        d[q] = l;
    }
    Vec share(n);  // of a coin's movement that the others do not explain
    for (size_t i = 0; i < n; ++i) share[i] = 1 / std::sqrt(own[i] * size[i]);
    for (size_t k = 0; k < kMoves.size(); ++k) {
        Vec beyond(n, 0.0);
        for (size_t q = 0; q < n; ++q) {
            const double* x = v.data() + q * n;
            double along = 0;
            for (size_t i = 0; i < n; ++i) along += peers[act[i]].moves[g][k] * std::sqrt(size[i]) * x[i];
            along /= d[q];
            for (size_t i = 0; i < n; ++i) beyond[i] += along * x[i];
        }
        for (size_t i = 0; i < n; ++i) {
            beyond[i] *= std::sqrt(size[i]) * share[i];
            rows[i][kInputs + k] = static_cast<float>(beyond[i]);
            for (size_t q = 0; q < kSaid.size(); ++q)
                if (kSaid[q] == k) rows[i][kInputs + kMoves.size() + q] = static_cast<float>(peers[act[i]].moves[g][k] - beyond[i] * share[i]);
        }
    }
    for (size_t i = 0; i < n; ++i) rows[i][kPlain - 1] = static_cast<float>(share[i]);
}

// ---- Open interest and the share of accounts that are long (strategy/rounds/w4.py, crowd).

// Where some of these inputs stand among the last kCrowd.
enum CrowdInput { Interest4 = 1, Own4 = 2, Interest24 = 4, Own24 = 5, Interest168 = 7, Own168 = 8, Accounts = 15, OwnAccounts = 16, AllAccounts = 23, AllInterest24 = 24 };

struct Crowded {
    Vec oi, ls, value, usualValue, usualLs;  // as logs, known an hour late, gaps of up to 3 hours filled
    Crowded(const Coin& k, const Track& t) : oi(late(k.interest)), ls(late(k.accounts)), value(kN) {
        for (size_t i = 0; i < kN; ++i) value[i] = oi[i] + t.lc[i];
        usualValue = ewmMean(value, alphaOfHalflife(360), 100);
        usualLs = ewmMean(ls, alphaOfHalflife(240), 48);
    }
    static Vec late(const std::vector<float>& x) {
        Vec out(kN, kNaN);
        double last = kNaN;
        int gap = 0;
        for (size_t i = std::max<size_t>(1, kN - kCrowdHours); i < kN; ++i) {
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
};

// These inputs of a coin at hour i. Those that need the other coins are finished by crowdAmong.
void crowdAt(const Crowded& w, const Alone& a, size_t i, float* x) {
    const Track& t = a.t;
    size_t at = 0;
    auto put = [&](double y) { x[at++] = static_cast<float>(std::isfinite(y) ? y : kNaN); };
    auto more = [&](size_t n) { return w.oi[i] - w.oi[i - n]; };
    for (const size_t n : {1, 4, 12, 24, 72, 168, 720}) {
        put(more(n));
        if (n == 4 || n == 24 || n == 168) put(more(n));
    }
    for (const size_t n : {4, 24, 168}) {
        const double move = t.lc[i] - t.lc[i - n];
        put(more(n) * (ok(move) ? (move > 0) - (move < 0) : kNaN));
    }
    put(w.value[i] - std::log(a.sums[Alone::Turnover].mean(i, 168, 24) * 24 + 1));
    put(w.value[i] - w.usualValue[i]);
    put(w.ls[i]);
    put(w.ls[i]);
    put(w.ls[i] - w.usualLs[i]);
    for (const size_t n : {1, 4, 24, 72, 168}) put(w.ls[i] - w.ls[i - n]);
}
void crowdAmong(const std::vector<float*>& rows) {
    Vec known;
    const auto middle = [&](size_t input) {
        known.clear();
        for (const float* x : rows)
            if (ok(x[kPlain + input])) known.push_back(x[kPlain + input]);
        return known.empty() ? kNaN : median(known);
    };
    for (const auto& [from, own] : {std::pair{Interest4, Own4}, {Interest24, Own24}, {Interest168, Own168}, {Accounts, OwnAccounts}}) {
        const double m = middle(from);
        for (float* x : rows) x[kPlain + own] = static_cast<float>(x[kPlain + from] - m);
    }
    const auto accounts = static_cast<float>(middle(Accounts)), interest = static_cast<float>(middle(Interest24));
    for (float* x : rows) {
        x[kPlain + AllAccounts] = accounts;
        x[kPlain + AllInterest24] = interest;
    }
}

// The 4-hour side: what a position costs, and what it makes from one decision to the next. Rows are the decisions worked out.
struct Bars {
    Vec vol, beta, cost;
    Vec ret, net;  // the move until the next decision, and less the funding paid meanwhile
    Vec first;     // what the first hour of it brings
    std::vector<char> live;
};
Vec barReturns(const Track& t, Vec& c) {
    c.assign(kBars, kNaN);
    for (size_t b = 0; b < kBars; ++b) c[b] = t.c[b * kBar + 3];
    Vec lc(kBars);
    for (size_t b = 0; b < kBars; ++b) lc[b] = std::log(c[b]);
    return diff(lc, 1);
}
Bars barsOf(const Coin& k, const Track& t, const Clock& clock, const Vec& btc, const Vec& btcVar) {
    Vec c, sq(kBars, kNaN);
    const Vec r = barReturns(t, c);
    for (size_t b = 0; b < kBars; ++b) sq[b] = r[b] * r[b];
    const Vec var = ewmMean(sq, alphaOfHalflife(120), 42), cov = ewmCov(r, btc, 180, 90);
    const auto known = [](double x) { return ok(x) ? x : 0.0; };
    const auto paid = [&](size_t i) { return i < kN ? known(k.funding[i]) : 0.0; };
    Bars o;
    for (size_t b = kFirst; b < kBars; ++b) {
        const size_t i = b * kBar + 3;
        o.vol.push_back(ok(var[b]) ? std::max(std::sqrt(var[b] * kPerDay), 0.01) : kNaN);
        const double beta = cov[b] / btcVar[b];
        o.beta.push_back(ok(beta) ? std::clamp(beta, 0.2, 2.5) : 1.0);
        o.cost.push_back(kFee + std::clamp(3e-4 * std::sqrt(1e8 / std::max(k.adv[clock.day(i)], 1e4)), 1e-4, 50e-4));
        o.ret.push_back(b + 1 < kBars ? known(c[b + 1] / c[b] - 1) : 0.0);
        double pay = 0;
        for (size_t h = i + 1; h <= i + kBar; ++h) pay += paid(h);
        o.net.push_back(o.ret.back() - pay);
        o.first.push_back(i + 1 < kN ? known(t.c[i + 1] / c[b] - 1) - paid(i + 1) : 0.0);
        o.live.push_back(ok(c[b]));
    }
    return o;
}

// The volatility of a book's own profit, one 4-hour bar at a time: pandas ewm(halflife 30 days).std().
struct Spread {
    double mean = 0, cov = 0, sw = 0, sw2 = 0, w = 0;
    int n = 0;
    void add(double x) {
        static const double keep = 1 - alphaOfHalflife(30 * kPerDay);
        if (n++ == 0) {
            mean = x;
            sw = sw2 = w = 1;
            return;
        }
        sw *= keep;
        sw2 *= keep * keep;
        w *= keep;
        const double old = mean;
        mean = (w * old + x) / (w + 1);
        cov = (w * (cov + (old - mean) * (old - mean)) + (x - mean) * (x - mean)) / (w + 1);
        sw += 1;
        sw2 += 1;
        w += 1;
    }
    double yearly() const {
        const double num = sw * sw, den = num - sw2;
        return n >= 20 * kPerDay && den > 0 ? std::sqrt(num / den * cov) * std::sqrt(365 * kPerDay) : kNaN;
    }
};

double scaleTo(double target, double vol) { return vol > 0 ? std::min(target / vol, 1e3) : 0.0; }

void capped(Vec& w, double k, const std::vector<char>& major, const flow::Params& prm) {
    double gross = 0;
    for (size_t j = 0; j < w.size(); ++j) {
        w[j] = std::clamp(w[j] * k, major[j] ? -prm.maxWeight : -prm.maxShort, prm.maxWeight);
        gross += std::fabs(w[j]);
    }
    const double cut = std::min(1.0, prm.maxGross / std::max(gross, 1e-9));
    for (double& x : w) x *= cut;
}

bool fits(const Coin& k) {
    return k.close.size() == kN && k.high.size() == kN && k.low.size() == kN && k.turnover.size() == kN && k.funding.size() == kN &&
           k.interest.size() == kN && k.accounts.size() == kN && k.premium.size() == kBars && k.member.size() == k.adv.size() && k.wide.size() == k.adv.size();
}

// Work shared out between a few threads.
void together(size_t jobs, const std::function<void(size_t)>& job) {
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t j; (j = next++) < jobs;) job(j);
    };
    std::vector<std::thread> pool;
    for (size_t t = 1; t < std::min<size_t>(std::min<size_t>(4, jobs), std::max(1u, std::thread::hardware_concurrency())); ++t) pool.emplace_back(work);
    work();
    for (auto& t : pool) t.join();
}

// Pearson's correlation, added up piece by piece.
struct Likeness {
    double n = 0, x = 0, y = 0, xx = 0, yy = 0, xy = 0;
    void add(double a, double b) {
        n += 1;
        x += a;
        y += b;
        xx += a * a;
        yy += b * b;
        xy += a * b;
    }
    void add(const Likeness& o) {
        n += o.n;
        x += o.x;
        y += o.y;
        xx += o.xx;
        yy += o.yy;
        xy += o.xy;
    }
    double value() const {
        const double d = (xx - x * x / n) * (yy - y * y / n);
        return n > 1 && d > 0 ? (xy - x * y / n) / std::sqrt(d) : 0.0;
    }
};

// The forecasts from decision `from` on: [coin][decision], in daily volatilities of the coin over a day; NaN where the
// coin is not one of those the engine looks at. With `bars` also the 4-hour side of every coin.
struct Forecasts {
    std::vector<Vec> first, second, plain;
    Crowd crowd;
};
Forecasts forecasts(const Market& m, const Engines& engines, size_t from, std::vector<Bars>* bars, size_t btc) {
    const size_t N = m.coins.size(), G = kRows - from;
    const Clock clock(m);
    const Tides tides(m, clock);
    Vec c, lead, leadVar;
    if (bars) {
        lead = barReturns(Track(m.coins[btc]), c);
        leadVar = ewmCov(lead, lead, 180, 90);
        bars->resize(N);
    }
    Forecasts out;
    for (auto* x : {&out.first, &out.second, &out.plain}) x->assign(N, Vec(kRows, kNaN));

    // Coin by coin: the first engine's forecasts, and what the second needs to see.
    std::vector<std::unique_ptr<Peer>> peer(N);
    std::vector<std::vector<float>> seen(N);  // rows of kInputs2, for the decisions in `row`
    std::vector<std::vector<int>> row(N);
    together(N, [&](size_t j) {
        const Coin& k = m.coins[j];
        const Track t(k);
        if (bars) (*bars)[j] = barsOf(k, t, clock, lead, leadVar);
        std::array<std::vector<size_t>, 2> at;  // the decisions each engine looks at it
        for (size_t g = from; g < kRows; ++g) {
            const size_t i = (kFirst + g) * kBar + 3, day = clock.day(i);
            if (!ok(t.c[i])) continue;
            if (in(k.member, day)) at[0].push_back(g);
            if (in(k.wide, day)) at[1].push_back(g);
        }
        if (at[0].empty() && at[1].empty()) return;
        const Alone alone(k, t);
        if (!at[0].empty()) {
            const Among among(t, tides.top);
            std::array<float, kInputs> x{};
            for (const size_t g : at[0]) {
                inputsAt(alone, among, tides.top, clock, g, x.data());
                out.first[j][g] = engines.first->forecast(x.data());
            }
        }
        if (!at[1].empty()) {
            const Among among(t, tides.wide);
            const Crowded crowded(k, t);
            row[j].assign(kRows, -1);
            seen[j].assign(at[1].size() * kInputs2, static_cast<float>(kNaN));
            for (size_t q = 0; q < at[1].size(); ++q) {
                float* x = seen[j].data() + q * kInputs2;
                inputsAt(alone, among, tides.wide, clock, at[1][q], x);
                crowdAt(crowded, alone, (kFirst + at[1][q]) * kBar + 3, x + kPlain);
                row[j][at[1][q]] = static_cast<int>(q);
            }
            peer[j] = std::make_unique<Peer>(t);
        }
    });

    // Decision by decision, in a few stretches: the coins against each other, and the second engine's forecasts.
    std::vector<Peer> peers;
    std::vector<size_t> coin;  // of each peer
    for (size_t j = 0; j < N; ++j)
        if (peer[j]) {
            peers.push_back(std::move(*peer[j]));
            peer[j].reset();
            coin.push_back(j);
        }
    struct Part {
        std::vector<std::vector<float>> shapes;
        Likeness like;
        double looked = 0, known = 0;
    };
    std::vector<Part> parts(std::min<size_t>(4, G));
    together(parts.size(), [&](size_t part) {
        const size_t a = from + G * part / parts.size(), b = from + G * (part + 1) / parts.size();
        Part& sum = parts[part];
        sum.shapes.resize(kCrowd);
        Pairs pairs(peers.size());
        size_t bar = 0;
        for (size_t g = a; g < b; ++g) {
            for (; bar + kLate <= kFirst + g; ++bar) pairs.add(peers, bar);
            std::vector<size_t> act;
            std::vector<float*> rows;
            for (size_t q = 0; q < peers.size(); ++q)
                if (const int r = row[coin[q]][g]; r >= 0) {
                    act.push_back(q);
                    rows.push_back(seen[coin[q]].data() + static_cast<size_t>(r) * kInputs2);
                }
            if (act.empty()) continue;
            if (act.size() >= 5) peersAt(peers, pairs, act, g, rows);
            crowdAmong(rows);
            const Vec y = engines.second->forecast({rows.begin(), rows.end()}, &sum.shapes), z = engines.plain->forecast({rows.begin(), rows.end()});
            for (size_t q = 0; q < act.size(); ++q) {
                out.second[coin[act[q]]][g] = y[q];
                out.plain[coin[act[q]]][g] = z[q];
                sum.like.add(y[q], z[q]);
                sum.looked += 1;
                sum.known += ok(rows[q][kPlain]) && ok(rows[q][kPlain + Accounts]);
            }
        }
    });
    for (size_t p = 1; p < parts.size(); ++p) {
        for (size_t i = 0; i < kCrowd; ++i) parts[0].shapes[i].insert(parts[0].shapes[i].end(), parts[p].shapes[i].begin(), parts[p].shapes[i].end());
        parts[0].like.add(parts[p].like);
        parts[0].looked += parts[p].looked;
        parts[0].known += parts[p].known;
    }
    Crowd& w = out.crowd;
    w.known = parts[0].looked > 0 ? parts[0].known / parts[0].looked : 0;
    w.alike = parts[0].like.value();
    w.odd = engines.second->odd(parts[0].shapes);
    w.used = w.known >= kKnown && w.alike >= kAlike && w.odd <= kOdd;
    return out;
}

bool whole(const Market& m, size_t& btc) {
    btc = m.coins.size();
    for (size_t j = 0; j < m.coins.size(); ++j) {
        if (!fits(m.coins[j])) return false;
        if (m.coins[j].base == "BTC") btc = j;
    }
    return btc < m.coins.size();
}

}  // namespace

const char* inputName(size_t i) { return i < kNames.size() ? kNames[i] : ""; }

double Trees::sum(uint32_t first, uint32_t last, const float* x) const {
    double s = 0;
    for (uint32_t t = first; t < last; ++t) {
        const Tree& tree = trees_[t];
        const Node* nodes = nodes_.data() + tree.node;
        int at = tree.leaves > 1 ? 0 : ~0;
        while (at >= 0) {
            const Node& n = nodes[at];
            float v = x[n.input];
            const int missing = n.flags >> 1;
            if (std::isnan(v) && missing != 2) v = 0;
            const bool gone = missing == 2 ? std::isnan(v) : missing == 1 && std::fabs(v) <= 1e-35f;
            at = (gone ? (n.flags & 1) != 0 : v <= n.threshold) ? n.left : n.right;
        }
        s += leaves_[tree.leaf + static_cast<uint32_t>(~at)];
    }
    return s;
}

bool Trees::add(const std::string& b, size_t& at, size_t end, size_t inputs) {
    Numbers in{b, at, end};
    const uint32_t leaves = in.get<uint8_t>();
    if (leaves == 0 || leaves > 127) return false;
    trees_.push_back({static_cast<uint32_t>(nodes_.size()), static_cast<uint32_t>(leaves_.size()), leaves});
    for (uint32_t i = 0; i + 1 < leaves; ++i) {
        const Node n = in.get<Node>();
        for (const int c : {static_cast<int>(n.left), static_cast<int>(n.right)})
            if (c >= 0 ? c <= static_cast<int>(i) || c + 1 >= static_cast<int>(leaves) : ~c >= static_cast<int>(leaves)) return false;
        if (n.input >= inputs) return false;
        nodes_.push_back(n);
    }
    for (uint32_t i = 0; i < leaves; ++i) leaves_.push_back(in.get<float>());
    at = in.at;
    return in.fine;
}

namespace {

// The file is whole: it starts as it should and its last number fits the rest.
bool sound(const std::string& b, const char* magic) {
    if (b.size() < 32 || b.compare(0, 8, magic) != 0) return false;
    uint32_t crc = 0;
    std::memcpy(&crc, b.data() + b.size() - 4, 4);
    return crc == crc32(b.data(), b.size() - 4);
}

}  // namespace

std::shared_ptr<const Model> Model::parse(const std::string& b) {
    if (!sound(b, "CWTREES1")) return nullptr;
    Numbers in{b, 8, b.size() - 4};
    auto m = std::make_shared<Model>();
    m->learnedTo_ = static_cast<double>(in.get<int64_t>());
    const uint32_t inputs = in.get<uint32_t>(), models = in.get<uint32_t>();
    if (inputs != kInputs || models == 0 || models > 64 || !in.madeFor(kInputs)) return nullptr;
    for (uint32_t g = 0; g < models && in.fine; ++g) {
        in.get<uint32_t>();  // hours ahead
        const double factor = in.get<double>();
        const uint32_t trees = in.get<uint32_t>(), first = m->trees_.size();
        for (uint32_t t = 0; t < trees && in.fine; ++t)
            if (!m->trees_.add(b, in.at, in.end, kInputs)) return nullptr;
        m->groups_.push_back({factor, first, m->trees_.size()});
    }
    return in.fine && in.at == in.end ? m : nullptr;
}

std::shared_ptr<const Model> Model::builtin() {
    static const std::shared_ptr<const Model> one = parse(std::string(reinterpret_cast<const char*>(kModelWords), kModelBytes));
    return one;
}

double Model::forecast(const float* x) const {
    double all = 0;
    for (const Group& g : groups_) all += trees_.sum(g.first, g.last, x) * g.factor;
    return all / static_cast<double>(groups_.size());
}

std::shared_ptr<const Second> Second::parse(const std::string& b) {
    if (!sound(b, "CWSECND1")) return nullptr;
    Numbers in{b, 8, b.size() - 4};
    auto m = std::make_shared<Second>();
    m->learnedTo_ = static_cast<double>(in.get<int64_t>());
    const uint32_t inputs = in.get<uint32_t>();
    m->share_ = in.get<uint32_t>();
    if ((inputs != kInputs2 && inputs != kPlain) || m->share_ >= kPlain || !in.madeFor(inputs)) return nullptr;
    const uint32_t models = in.get<uint32_t>();
    if (models == 0 || models > 64) return nullptr;
    for (uint32_t g = 0; g < models && in.fine; ++g) {
        const bool beyond = in.get<uint32_t>() != 0;
        const double factor = in.get<double>();
        const uint32_t trees = in.get<uint32_t>(), first = m->trees_.size();
        for (uint32_t t = 0; t < trees && in.fine; ++t)
            if (!m->trees_.add(b, in.at, in.end, inputs)) return nullptr;
        m->groups_.push_back({beyond, factor, first, m->trees_.size()});
    }
    const uint32_t nets = in.get<uint32_t>(), own = in.get<uint32_t>(), twice = in.get<uint32_t>();
    m->h1_ = twice / 2;
    m->h2_ = in.get<uint32_t>();
    if (!in.fine || nets == 0 || nets > 64 || own > inputs || m->h1_ == 0 || m->h1_ > 4096 || twice % 2 || m->h2_ == 0 || m->h2_ > 4096) return nullptr;
    for (size_t i = 0; i < inputs && in.fine; ++i) {
        const uint32_t k = in.get<uint32_t>();
        if (k > 4096) return nullptr;
        Knots q;
        q.x = in.floats(k);
        q.y = in.floats(k);
        for (size_t z = 1; z < q.x.size(); ++z)
            if (!(q.x[z] > q.x[z - 1])) return nullptr;
        m->knots_.push_back(std::move(q));
    }
    for (uint32_t i = 0; i < own; ++i) {
        m->own_.push_back(in.get<uint8_t>());
        if (m->own_.back() >= inputs) return nullptr;
    }
    const size_t width = inputs + own, h1 = m->h1_, h2 = m->h2_;
    for (uint32_t i = 0; i < nets && in.fine; ++i) {
        Net n;
        n.a = in.floats(width * h1);
        n.ab = in.floats(h1);
        n.b = in.floats(2 * h1 * h2);
        n.bb = in.floats(h2);
        n.c = in.floats(h2 * 2);
        n.cb = in.floats(2);
        m->nets_.push_back(std::move(n));
    }
    if (in.get<uint32_t>() != inputs - kPlain) return nullptr;
    m->usual_ = in.floats(4 * (inputs - kPlain));
    return in.fine && in.at == in.end ? m : nullptr;
}

std::shared_ptr<const Second> Second::builtin() {
    static const std::shared_ptr<const Second> one = parse(std::string(reinterpret_cast<const char*>(kSecondWords), kSecondBytes));
    return one;
}
std::shared_ptr<const Second> Second::plain() {
    static const std::shared_ptr<const Second> one = parse(std::string(reinterpret_cast<const char*>(kPlainWords), kPlainBytes));
    return one;
}

int Second::odd(std::vector<std::vector<float>>& shapes) const {
    // The q-th quantile, between its two neighbours as numpy does it.
    const auto quantile = [](std::vector<float>& v, double q) {
        const double at = q * static_cast<double>(v.size() - 1);
        const auto lo = static_cast<long>(at);
        std::nth_element(v.begin(), v.begin() + lo, v.end());
        const double a = v[static_cast<size_t>(lo)];
        const double b = lo + 1 < static_cast<long>(v.size()) ? *std::min_element(v.begin() + lo + 1, v.end()) : a;
        return a + (b - a) * (at - static_cast<double>(lo));
    };
    const size_t n = usual_.size() / 4;
    int odd = 0;
    for (size_t i = 0; i < n; ++i) {
        std::vector<float>& v = shapes.at(i);
        if (v.empty()) {
            ++odd;
            continue;
        }
        const double middle = quantile(v, 0.5), spread = quantile(v, 0.9) - quantile(v, 0.1);
        odd += !(middle >= usual_[i] - kSlack && middle <= usual_[n + i] + kSlack && spread >= usual_[2 * n + i] / kWidth && spread <= usual_[3 * n + i] * kWidth);
    }
    return odd;
}

std::vector<double> Second::forecast(const std::vector<const float*>& rows, std::vector<std::vector<float>>* shapes) const {
    const size_t n = rows.size(), inputs = knots_.size(), width = inputs + own_.size();
    std::vector<double> out(n, 0.0);
    if (n == 0) return out;
    // What the networks see: every input on a normal shape by its place among the values it was fitted on, and by its rank
    // among the coins of the hour (-1 to 1). In the middle when it is not known.
    std::vector<float> seen(n * width, 0.f);
    for (size_t j = 0; j < inputs; ++j) {
        const Knots& q = knots_[j];
        if (q.x.size() < 2) continue;
        std::vector<float>* keep = shapes && j >= kPlain ? &(*shapes)[j - kPlain] : nullptr;
        for (size_t r = 0; r < n; ++r) {
            const double v = rows[r][j];
            if (!std::isfinite(v)) continue;
            const size_t hi = static_cast<size_t>(std::upper_bound(q.x.begin(), q.x.end(), v, [](double a, float b) { return a < b; }) - q.x.begin());
            double y = 0;
            if (hi == 0) y = q.y.front();
            else if (hi == q.x.size()) y = q.y.back();
            else y = q.y[hi - 1] + (static_cast<double>(q.y[hi]) - q.y[hi - 1]) / (static_cast<double>(q.x[hi]) - q.x[hi - 1]) * (v - q.x[hi - 1]);
            seen[r * width + j] = static_cast<float>(y);
            if (keep) keep->push_back(static_cast<float>(y));
        }
    }
    std::vector<std::pair<float, size_t>> order;
    for (size_t q = 0; q < own_.size(); ++q) {
        order.clear();
        for (size_t r = 0; r < n; ++r)
            if (const float v = rows[r][own_[q]]; !std::isnan(v)) order.push_back({v, r});
        std::sort(order.begin(), order.end());
        for (size_t a = 0, b = 0; a < order.size(); a = b) {
            while (b < order.size() && order[b].first == order[a].first) ++b;
            const double rank = static_cast<double>(a + 1 + b) / 2 / static_cast<double>(order.size());  // ties share their mean rank
            for (size_t z = a; z < b; ++z) seen[order[z].second * width + inputs + q] = static_cast<float>((rank - 0.5) * 2);
        }
    }
    const auto wake = [](std::vector<float>& x) {
        for (float& v : x) v = v / (1 + std::exp(-v));
    };
    // y += v * x
    const auto along = [](float* y, float v, const float* x, size_t k) {
        for (size_t i = 0; i < k; ++i) y[i] += v * x[i];
    };
    std::vector<float> h(h1_), all(n * h1_), mean(h1_), base(h2_), top(h2_);
    std::vector<double> nets(n, 0.0);
    for (const Net& net : nets_) {
        std::fill(mean.begin(), mean.end(), 0.f);
        for (size_t r = 0; r < n; ++r) {
            h = net.ab;
            for (size_t i = 0; i < width; ++i)
                if (const float v = seen[r * width + i]; v != 0) along(h.data(), v, net.a.data() + i * h1_, h1_);
            wake(h);
            std::copy(h.begin(), h.end(), all.begin() + static_cast<long>(r * h1_));
            along(mean.data(), 1.f / static_cast<float>(n), h.data(), h1_);
        }
        // Every coin sees the mean of the field.
        base = net.bb;
        for (size_t i = 0; i < h1_; ++i) along(base.data(), mean[i], net.b.data() + (h1_ + i) * h2_, h2_);
        for (size_t r = 0; r < n; ++r) {
            top = base;
            for (size_t i = 0; i < h1_; ++i) along(top.data(), all[r * h1_ + i], net.b.data() + i * h2_, h2_);
            wake(top);
            double y[2] = {net.cb[0], net.cb[1]};
            for (size_t i = 0; i < h2_; ++i)
                for (size_t z = 0; z < 2; ++z) y[z] += static_cast<double>(top[i]) * net.c[i * 2 + z];
            nets[r] += (y[0] + rows[r][share_] * y[1]) / static_cast<double>(nets_.size());
        }
    }
    for (size_t r = 0; r < n; ++r) {
        double trees = 0;
        for (const Group& g : groups_) trees += trees_.sum(g.first, g.last, rows[r]) * g.factor * (g.beyond ? static_cast<double>(rows[r][share_]) : 1.0);
        out[r] = 0.5 * trees + 0.5 * nets[r];
    }
    return out;
}

std::vector<std::vector<float>> inputsNow(const Market& m, bool second) {
    size_t btc = 0;
    if (!whole(m, btc)) return {};
    const Clock clock(m);
    const Tides tides(m, clock);
    const size_t g = kRows - 1, i = (kFirst + g) * kBar + 3, day = clock.day(i);
    std::vector<std::vector<float>> x(m.coins.size());
    std::vector<Peer> peers;
    std::vector<size_t> act;
    std::vector<float*> rows;
    for (size_t j = 0; j < m.coins.size(); ++j) {
        const Coin& k = m.coins[j];
        const Track t(k);
        if (second && std::any_of(k.wide.begin(), k.wide.end(), [](char y) { return y != 0; })) peers.emplace_back(t);
        if (!in(second ? k.wide : k.member, day) || !ok(t.c[i])) continue;
        const Tide& tide = second ? tides.wide : tides.top;
        x[j].assign(second ? kInputs2 : kInputs, static_cast<float>(kNaN));
        const Alone alone(k, t);
        inputsAt(alone, Among(t, tide), tide, clock, g, x[j].data());
        if (second) {
            crowdAt(Crowded(k, t), alone, i, x[j].data() + kPlain);
            act.push_back(peers.size() - 1);
            rows.push_back(x[j].data());
        }
    }
    if (act.size() >= 5) {
        Pairs pairs(peers.size());
        for (size_t bar = 0; bar + kLate <= kFirst + g; ++bar) pairs.add(peers, bar);
        peersAt(peers, pairs, act, g, rows);
    }
    if (second) crowdAmong(rows);
    return x;
}

std::array<std::vector<double>, 3> forecastsNow(const Market& m, const Engines& engines) {
    std::array<std::vector<double>, 3> out;
    size_t btc = 0;
    if (!whole(m, btc) || !engines) return out;
    const Forecasts p = forecasts(m, engines, kRows - 1, nullptr, btc);
    size_t e = 0;
    for (const auto* x : {&p.first, &p.second, &p.plain}) {
        for (const Vec& y : *x) out[e].push_back(y.back());
        ++e;
    }
    return out;
}

Decision decide(const Market& m, const std::vector<std::vector<double>>& book, const Engines& engines, const flow::Params& prm) {
    Decision d;
    const size_t N = m.coins.size();
    size_t btc = 0;
    if (!whole(m, btc) || book.size() != kRows || !engines) return d;
    std::vector<char> major(N, 0);
    for (size_t j = 0; j < N; ++j) major[j] = m.coins[j].base == "BTC" || m.coins[j].base == "ETH";
    std::vector<Bars> bars;
    const Forecasts p = forecasts(m, engines, 0, &bars, btc);
    d.crowd = p.crowd;
    const std::vector<Vec>& second = p.crowd.used ? p.second : p.plain;

    // The last 90 days again, from no positions. What the forecasts alone would make in the first hour after each decision
    // gives the units in which the daily book becomes a forecast too, half and half (that measure, kept as it was tested,
    // leaves the book about a third of the risk). A coin moves only to the edge of the zone where trading pays for itself,
    // inside the caps, and the whole is sized to the target volatility.
    Vec w(N, 0.0), mu(N);
    std::vector<char> can(N);
    Spread own, both;
    double w1 = kNaN, w2 = kNaN, m0 = kNaN, m1 = kNaN, m2 = kNaN;  // profits of the bars before, the last one not used yet
    for (size_t g = 0; g < kRows; ++g) {
        if (ok(w2)) own.add(w2);
        if (ok(m2)) both.add(m2);
        m2 = m1;
        m1 = m0;
        const double es = scaleTo(prm.targetVol, own.yearly()), k = scaleTo(prm.targetVol, both.yearly());
        const double most = k > 0 ? prm.maxWeight / k : 1e9;
        // What the forecasts bet on Bitcoin's moves is taken out.
        double num = 0, den = 0;
        for (size_t j = 0; j < N; ++j) {
            const double a = p.first[j][g], b = second[j][g];
            mu[j] = (ok(b) ? 0.5 * a + 0.5 * b : a) * bars[j].vol[g];
            can[j] = ok(mu[j]) && bars[j].live[g];  // one of the kTop: only those have a forecast of the first engine
            if (!can[j]) continue;
            const double q = bars[j].beta[g] / (bars[j].vol[g] * bars[j].vol[g]);
            num += q * mu[j];
            den += q * bars[j].beta[g];
        }
        const double bet = num / std::max(den, 1e-12);
        double pw = 0, pm = 0;
        bool wished = false, held = false;
        for (size_t j = 0; j < N; ++j) {
            const double vol = bars[j].vol[g], unit = kRisk * vol * vol;
            mu[j] = can[j] ? mu[j] - bet * bars[j].beta[g] : 0.0;
            if (can[j] && mu[j] != 0) {
                pw += mu[j] / unit * bars[j].first[g];
                wished = true;
            }
            const double want = es > 0 ? book[g][j] / es : 0.0;
            if (!(can[j] || want != 0) || !bars[j].live[g] || !ok(vol)) {
                w[j] = 0;
                continue;
            }
            const double hope = (1 - kBook) * mu[j] + kBook * unit * want, pays = kHurdle * (1 - kBook) * bars[j].cost[g];
            w[j] = std::clamp(w[j], (hope - pays) / unit, (hope + pays) / unit);
            w[j] = std::clamp(w[j], major[j] ? -most : -most * prm.maxShort / prm.maxWeight, most);
        }
        if (g + 1 == kRows) {
            d.engineScale = es;
            d.scale = k;
            d.weights = w;
            capped(d.weights, k, major, prm);
            for (size_t j = 0; j < N; ++j) {
                d.vol.push_back(bars[j].vol[g]);
                d.forecast.push_back(can[j] ? mu[j] : kNaN);
                d.forecasts += can[j];
            }
        }
        for (size_t j = 0; j < N; ++j) {
            pm += w[j] * bars[j].net[g];
            held = held || w[j] != 0;
            w[j] *= 1 + bars[j].ret[g];
        }
        w2 = w1;
        w1 = wished ? pw : kNaN;
        m0 = held ? pm : kNaN;
    }
    return d;
}

}  // namespace cw::learned
