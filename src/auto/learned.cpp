#include "auto/learned.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>

#include "auto/series.hpp"
#include "core/util.hpp"

namespace cw::learned {

namespace {

using namespace series;

#include "auto/learned_model.inc"

constexpr size_t kN = static_cast<size_t>(kHours);
constexpr size_t kBars = kN / kBar;                             // 4-hour bars
constexpr size_t kRows = static_cast<size_t>(kReplay) + 1;      // decisions worked out: the last one is now
constexpr size_t kFirst = kBars - kRows;                        // the first of them, as a bar
constexpr double kHour = 3600, kPerDay = 24.0 / kBar;
constexpr double kFee = 5.5e-4, kHurdle = 1.5, kRisk = 20;      // as tested: strategy/rounds/v8.py

// The inputs in the order the models were fitted on (strategy/relearn.py).
constexpr std::array<const char*, kInputs> kNames = {
    "move 1h", "move 4h", "own 4h", "market 4h", "move 12h", "move 24h", "own 24h", "market 24h", "move 72h", "own 72h",
    "move 168h", "own 168h", "market 168h", "move 336h", "move 720h", "own 720h", "market 720h", "move 1440h", "low", "high",
    "worst hour of 24", "best hour of 24", "turnover 1h/168h", "turnover 4h/168h", "turnover 24h/720h", "turnover 168h/1440h",
    "funding 24h", "funding 168h", "funding 720h", "funding 24h less 168h", "premium 4h", "premium 24h", "place in range 24h",
    "place in range 168h", "place in range 720h", "place in range 2160h", "volatility 24h/usual", "volatility 168h/1440h",
    "volatility", "turnover", "age", "beta", "share of own movement", "steadiness 336h", "steadiness 720h", "closes high 120h",
    "herd", "market volatility", "share rising 720h", "hour", "weekday"};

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

bool in(const Coin& k, size_t day) { return day < k.member.size() && k.member[day]; }

// What the coins do together, hour by hour.
struct Tide {
    Vec m, sum, vol, sq, base, herd, fast, rising;
    Tide(const Market& mk, const Clock& clock) : m(kN, 0.0), sum(kN + 1, 0.0), sq(kN), herd(kN), fast(kN), rising(kN) {
        Vec rs(kN, 0.0), zs(kN, 0.0), zz(kN, 0.0), up(kN, 0.0);
        std::vector<int> nr(kN, 0), nz(kN, 0), nu(kN, 0);
        for (const Coin& k : mk.coins) {
            if (std::none_of(k.member.begin(), k.member.end(), [](char x) { return x != 0; })) continue;
            const Track t(k);
            for (size_t i = 0; i < kN; ++i) {
                if (!in(k, clock.day(i)) || !ok(t.c[i])) continue;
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

// Calls row(decision, inputs, hourly volatility) for each decision from `from` on where the coin is one of the kTop.
template <class F>
void inputsOf(const Coin& k, const Clock& clock, const Tide& tide, size_t from, F row) {
    bool any = false;
    for (size_t g = from; g < kRows; ++g) any = any || in(k, clock.day((kFirst + g) * kBar + 3));
    if (!any) return;
    const Track t(k);
    const Vec high = wide(k.high), low = wide(k.low);
    Vec z(kN, kNaN), away(kN), sq(kN, kNaN), raw(kN), own(kN, kNaN), rm(kN), place(kN), turnover(kN), funding(kN), premium = wide(k.premium);
    for (size_t i = 0; i < kN; ++i) {
        const double r = t.r[i], x = std::clamp(r, -0.2, 0.2);
        if (i > 0) z[i] = r / t.v[i - 1];
        away[i] = std::fabs(r);
        if (ok(r)) sq[i] = x * x;
        raw[i] = r * r;
        rm[i] = r * tide.m[i];
        place[i] = high[i] > low[i] ? (2 * t.c[i] - high[i] - low[i]) / (high[i] - low[i]) : kNaN;
        turnover[i] = std::isnan(k.turnover[i]) ? 0.0 : k.turnover[i];
        funding[i] = std::isnan(k.funding[i]) ? 0.0 : k.funding[i];
    }
    Vec beta = ewmMean(rm, alphaOfHalflife(720), 240);
    for (size_t i = 0; i < kN; ++i) {
        beta[i] /= tide.base[i];
        if (ok(beta[i])) beta[i] = std::clamp(beta[i], 0.0, 3.0);
        own[i] = std::pow(t.r[i] - beta[i] * tide.m[i], 2);
    }
    const Sums sAway(away), sSq(sq), sRaw(raw), sOwn(own), sPlace(place), sTurn(turnover), sFund(funding), sPrem(premium);
    const Vec worst = extreme(z, 24, 12, 1), best = extreme(z, 24, 12, -1);
    constexpr std::array<size_t, 4> kRanges = {24, 168, 720, 2160};
    std::array<Vec, 4> lo, hi;
    for (size_t q = 0; q < kRanges.size(); ++q) {
        lo[q] = extreme(low, kRanges[q], static_cast<int>(kRanges[q] / 2), 1);
        hi[q] = extreme(high, kRanges[q], static_cast<int>(kRanges[q] / 2), -1);
    }
    // Older than the data's own start counts from there, as in the fit (2020-01-01).
    const double listed = std::max(k.listed, 1577836800.0) / kHour;
    std::array<float, kInputs> x{};
    for (size_t g = from; g < kRows; ++g) {
        const size_t bar = kFirst + g, i = bar * kBar + 3, day = clock.day(i);
        if (!in(k, day) || !ok(t.c[i])) continue;
        size_t at = 0;
        auto put = [&](double y) { x[at++] = static_cast<float>(y); };
        for (const size_t n : {1, 4, 12, 24, 72, 168, 336, 720, 1440}) {
            const double root = std::sqrt(static_cast<double>(n));
            const double move = ok(t.r[i + 1 - n]) ? t.total(i, n) : kNaN, together = tide.total(i, n), unit = t.v[i - n] * root;
            put(move / unit);
            if (n == 4 || n == 24 || n == 72 || n == 168 || n == 720) put((move - together) / unit);
            if (n == 4 || n == 24 || n == 168 || n == 720) put(together / (std::max(tide.vol[i], 1e-4) * root));
        }
        put((std::log(low[i]) - t.lc[i - 1]) / t.v[i - 1]);
        put((std::log(high[i]) - t.lc[i - 1]) / t.v[i - 1]);
        put(worst[i]);
        put(best[i]);
        auto busy = [&](size_t n) { return std::log(std::max(sTurn.mean(i, n, 1), 0.0) + 1); };
        put(busy(1) - busy(168));
        put(busy(4) - busy(168));
        put(busy(24) - busy(720));
        put(busy(168) - busy(1440));
        auto paid = [&](size_t n) { return sFund.sum(i, n, 1) / static_cast<double>(n) * 24; };
        put(paid(24));
        put(paid(168));
        put(paid(720));
        put(paid(24) - paid(168));
        put(premium[bar]);
        put(sPrem.mean(bar, 6, 3));
        for (size_t q = 0; q < kRanges.size(); ++q) put((t.c[i] - lo[q][i]) / (hi[q][i] - lo[q][i]));
        auto swing = [&](size_t n) { return std::sqrt(std::max(sSq.mean(i, n, static_cast<int>(n / 2)), 0.0)); };
        put(std::log(swing(24) / t.v[i]));
        put(std::log(swing(168) / swing(1440)));
        put(std::log(t.v[i]));
        put(std::log(k.adv[day]));
        put(std::log(static_cast<double>(clock.first + static_cast<long>(i) + 1) - listed));
        put(beta[i]);
        put(std::sqrt(sOwn.mean(i, 720, 360) / sRaw.mean(i, 720, 360)));
        put(t.total(i, 336) / sAway.sum(i, 336, 168));
        put(t.total(i, 720) / sAway.sum(i, 720, 360));
        put(sPlace.mean(i, 120, 60));
        put(tide.herd[i]);
        put(tide.fast[i]);
        put(tide.rising[i]);
        const long hour = clock.first + static_cast<long>(i) + 1;
        put(static_cast<double>(hour % 24));
        put(static_cast<double>((hour / 24 + 3) % 7));  // Monday is 0
        row(g, x.data(), t.v[i]);
    }
}

// The 4-hour side: what a position costs, moves and pays from one decision to the next. Rows are the decisions worked out.
struct Bars {
    Vec vol, beta, cost, ret, pay;
    std::vector<char> live;
};
Vec barReturns(const Coin& k, Vec& c) {
    const Track t(k);
    c.assign(kBars, kNaN);
    for (size_t b = 0; b < kBars; ++b) c[b] = t.c[b * kBar + 3];
    Vec lc(kBars);
    for (size_t b = 0; b < kBars; ++b) lc[b] = std::log(c[b]);
    return diff(lc, 1);
}
Bars barsOf(const Coin& k, const Vec& btc, const Vec& btcVar) {
    Vec c, sq(kBars, kNaN), busy(kBars, 0.0);
    const Vec r = barReturns(k, c);
    for (size_t b = 0; b < kBars; ++b) {
        sq[b] = r[b] * r[b];
        for (size_t i = b * kBar; i < (b + 1) * kBar; ++i) busy[b] += std::isnan(k.turnover[i]) ? 0.0 : k.turnover[i];
    }
    const Vec var = ewmMean(sq, alphaOfHalflife(120), 42), cov = ewmCov(r, btc, 180, 90);
    Bars o;
    Vec sorted;  // the turnovers of a day, known and in the last 30 days
    Vec day(kBars, kNaN);
    for (size_t b = 0; b < kBars; ++b) {
        double q = 0;
        for (size_t i = b + 1 >= 6 ? b - 5 : 0; i <= b; ++i) q += busy[i];
        if (ok(c[b]) && q > 0) {
            day[b] = q;
            sorted.insert(std::upper_bound(sorted.begin(), sorted.end(), q), q);
        }
        if (b >= 180 && ok(day[b - 180])) sorted.erase(std::lower_bound(sorted.begin(), sorted.end(), day[b - 180]));
        if (b < kFirst) continue;
        const size_t n = sorted.size();
        const double adv = n >= 30 ? (n % 2 ? sorted[n / 2] : (sorted[n / 2 - 1] + sorted[n / 2]) / 2) : 0.0;
        o.vol.push_back(ok(var[b]) ? std::max(std::sqrt(var[b] * kPerDay), 0.01) : kNaN);
        const double beta = cov[b] / btcVar[b];
        o.beta.push_back(ok(beta) ? std::clamp(beta, 0.2, 2.5) : 1.0);
        o.cost.push_back(kFee + std::clamp(3e-4 * std::sqrt(1e8 / std::max(adv, 1e4)), 1e-4, 50e-4));
        const double ret = b + 1 < kBars ? c[b + 1] / c[b] - 1 : 0.0;
        o.ret.push_back(ok(ret) ? ret : 0.0);
        double pay = 0;
        for (size_t i = (b + 1) * kBar + 1; i <= (b + 2) * kBar && i < kN; ++i) pay += std::isnan(k.funding[i]) ? 0.0 : k.funding[i];
        o.pay.push_back(pay);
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
           k.premium.size() == kBars && k.member.size() == k.adv.size();
}

}  // namespace

const char* inputName(size_t i) { return i < kNames.size() ? kNames[i] : ""; }

std::shared_ptr<const Model> Model::parse(const std::string& b) {
    static constexpr char kMagic[] = "CWTREES1";
    if (b.size() < 32 || b.compare(0, 8, kMagic) != 0) return nullptr;
    size_t at = 8;
    const size_t end = b.size() - 4;
    bool fine = true;
    auto get = [&](auto v) {
        if (!fine || end - at < sizeof v) {
            fine = false;
            return decltype(v){};
        }
        std::memcpy(&v, b.data() + at, sizeof v);
        at += sizeof v;
        return v;
    };
    uint32_t crc = 0;
    std::memcpy(&crc, b.data() + end, 4);
    if (crc != crc32(b.data(), end)) return nullptr;
    auto m = std::make_shared<Model>();
    m->learnedTo_ = static_cast<double>(get(int64_t{}));
    const uint32_t inputs = get(uint32_t{}), models = get(uint32_t{});
    if (inputs != kInputs || models == 0 || models > 64) return nullptr;
    for (const char* name : kNames) {
        const size_t n = get(uint8_t{});
        if (!fine || end - at < n || b.compare(at, n, name) != 0 || std::strlen(name) != n) return nullptr;
        at += n;
    }
    for (uint32_t g = 0; g < models && fine; ++g) {
        get(uint32_t{});  // hours ahead
        const double factor = get(double{});
        const uint32_t trees = get(uint32_t{});
        m->groups_.push_back({factor, static_cast<uint32_t>(m->trees_.size()), 0});
        for (uint32_t t = 0; t < trees && fine; ++t) {
            const uint32_t leaves = get(uint8_t{});
            if (leaves == 0 || leaves > 127) return nullptr;
            m->trees_.push_back({static_cast<uint32_t>(m->nodes_.size()), static_cast<uint32_t>(m->leaves_.size()), leaves});
            for (uint32_t i = 0; i + 1 < leaves; ++i) {
                const Node n = get(Node{});
                for (const int c : {static_cast<int>(n.left), static_cast<int>(n.right)})
                    if (c >= 0 ? c <= static_cast<int>(i) || c + 1 >= static_cast<int>(leaves) : ~c >= static_cast<int>(leaves)) return nullptr;
                if (n.input >= kInputs) return nullptr;
                m->nodes_.push_back(n);
            }
            for (uint32_t i = 0; i < leaves; ++i) m->leaves_.push_back(get(float{}));
        }
        m->groups_.back().last = static_cast<uint32_t>(m->trees_.size());
    }
    return fine && at == end ? m : nullptr;
}

std::shared_ptr<const Model> Model::builtin() {
    static const std::shared_ptr<const Model> one = parse(std::string(reinterpret_cast<const char*>(kModelWords), kModelBytes));
    return one;
}

double Model::forecast(const float* x) const {
    double all = 0;
    for (const Group& g : groups_) {
        double s = 0;
        for (uint32_t t = g.first; t < g.last; ++t) {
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
        all += s * g.factor;
    }
    return all / static_cast<double>(groups_.size());
}

std::vector<float> inputsNow(const Market& m, size_t coin) {
    std::vector<float> out;
    const Clock clock(m);
    const Tide tide(m, clock);
    inputsOf(m.coins.at(coin), clock, tide, kRows - 1, [&](size_t, const float* x, double) { out.assign(x, x + kInputs); });
    return out;
}

Decision decide(const Market& m, const std::vector<std::vector<double>>& book, const Model& model, const flow::Params& prm) {
    Decision d;
    const size_t N = m.coins.size();
    size_t btc = N;
    std::vector<char> major(N, 0);
    for (size_t j = 0; j < N; ++j) {
        if (!fits(m.coins[j])) return d;
        if (m.coins[j].base == "BTC") btc = j;
        major[j] = m.coins[j].base == "BTC" || m.coins[j].base == "ETH";
    }
    if (btc == N || book.size() != kRows) return d;
    const Clock clock(m);
    const Tide tide(m, clock);
    Vec c;
    const Vec lead = barReturns(m.coins[btc], c), leadVar = ewmCov(lead, lead, 180, 90);

    // Forecasts and 4-hour bars, a few coins at a time.
    std::vector<Bars> bars(N);
    std::vector<Vec> ahead(N, Vec(kRows, kNaN));
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t j; (j = next++) < N;) {
            bars[j] = barsOf(m.coins[j], lead, leadVar);
            inputsOf(m.coins[j], clock, tide, 0, [&](size_t g, const float* x, double vol) { ahead[j][g] = model.forecast(x) * vol * std::sqrt(24.0); });
        }
    };
    std::vector<std::thread> pool;
    for (size_t t = 1; t < std::min<size_t>(4, std::max(1u, std::thread::hardware_concurrency())); ++t) pool.emplace_back(work);
    work();
    for (auto& t : pool) t.join();

    // The last 90 days again, from no positions: the engine's moves, its own volatility, the mix's.
    Vec w(N, 0.0), e(N), mix(N);
    Spread own, both;
    double w1 = kNaN, w2 = kNaN, m1 = kNaN, m2 = kNaN;  // profit of the bar before, and of the one before that
    for (size_t g = 0; g < kRows; ++g) {
        if (ok(w2)) own.add(w2);
        if (ok(m2)) both.add(m2);
        // What the forecasts bet on Bitcoin's moves is taken out.
        double num = 0, den = 0;
        std::vector<char> can(N, 0);
        for (size_t j = 0; j < N; ++j) {
            can[j] = ok(ahead[j][g]) && bars[j].live[g];
            if (!can[j]) continue;
            const double v = ok(bars[j].vol[g]) ? bars[j].vol[g] : 1.0, q = bars[j].beta[g] / (v * v);
            num += q * ahead[j][g];
            den += q * bars[j].beta[g];
        }
        const double k = num / std::max(den, 1e-12);
        double gross = 0;
        for (size_t j = 0; j < N; ++j) {
            if (!can[j]) {
                w[j] = 0;
                continue;
            }
            const double mu = ahead[j][g] - k * bars[j].beta[g], v = ok(bars[j].vol[g]) ? bars[j].vol[g] : 1.0, unit = kRisk * v * v;
            w[j] = std::clamp(w[j], (mu - kHurdle * bars[j].cost[g]) / unit, (mu + kHurdle * bars[j].cost[g]) / unit);
            gross += std::fabs(w[j]);
        }
        const double es = scaleTo(prm.targetVol, own.yearly());
        e = w;
        capped(e, es, major, prm);
        double pw = 0, pm = 0, held = 0;
        for (size_t j = 0; j < N; ++j) {
            mix[j] = 0.5 * book[g][j] + 0.5 * e[j];
            const double net = bars[j].ret[g] - bars[j].pay[g];
            pw += w[j] * net;
            pm += mix[j] * net;
            held += std::fabs(mix[j]);
        }
        if (g + 1 == kRows) {
            d.engine = w;
            d.engineScale = es;
            d.scale = scaleTo(prm.targetVol, both.yearly());
            capped(mix, d.scale, major, prm);
            d.weights = mix;
            for (size_t j = 0; j < N; ++j) {
                d.vol.push_back(bars[j].vol[g]);
                d.forecast.push_back(can[j] ? ahead[j][g] - k * bars[j].beta[g] : kNaN);
                d.forecasts += can[j];
            }
        }
        w2 = w1;
        w1 = gross > 0 ? pw : kNaN;
        m2 = m1;
        m1 = held > 0 && es > 0 ? pm : kNaN;
        for (size_t j = 0; j < N; ++j) w[j] *= 1 + bars[j].ret[g];
    }
    return d;
}

}  // namespace cw::learned
