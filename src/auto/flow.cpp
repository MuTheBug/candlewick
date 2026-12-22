#include "auto/flow.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <numeric>

#include "core/util.hpp"

namespace cw::flow {

namespace {

using Vec = std::vector<double>;
using Mat = std::vector<Vec>;  // [coin][day]

enum class Factor { Carry, Dcarry, Mom, Resmom, Hi, Lowvol, Clv, Smooth };
struct Use {
    Factor f;
    int param;
    double weight;
};
struct Config {
    int n;             // coins ranked
    double q;          // ranks inside +-q are not held
    int smooth;        // EMA span of the scores, days
    int minAge;        // days since listing
    bool betaNeutral;  // sides balanced by beta to BTC, or by dollars
    double trendShare;
    int trendN;
    std::vector<int> lookbacks;
    double trendShort;  // share of the short side of the trend book kept
    std::vector<Use> factors;
};
#include "auto/flow_data.inc"

bool ok(double x) { return !std::isnan(x); }

// ---- pandas, column by column ----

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
double sum(const Vec& v) { return std::accumulate(v.begin(), v.end(), 0.0); }
double mean(const Vec& v) { return sum(v) / static_cast<double>(v.size()); }
double sd(const Vec& v) {
    if (v.size() < 2) return kNaN;
    if (std::all_of(v.begin(), v.end(), [&](double a) { return a == v[0]; })) return 0;
    const double m = mean(v);
    double s = 0;
    for (double a : v) s += (a - m) * (a - m);
    return std::sqrt(s / static_cast<double>(v.size() - 1));
}
double median(Vec& v) {
    std::sort(v.begin(), v.end());
    const size_t m = v.size() / 2;
    return v.size() % 2 ? v[m] : (v[m - 1] + v[m]) / 2;
}
double maxOf(const Vec& v) { return *std::max_element(v.begin(), v.end()); }

double alphaOfHalflife(double hl) { return 1 - std::exp(-std::log(2.0) / hl); }

// Series.ewm(alpha, min_periods).mean(), adjust=True, ignore_na=False.
Vec ewmMean(const Vec& x, double alpha, int minPeriods) {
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
Vec ewmCov(const Vec& x, const Vec& y, double halflife, int minPeriods) {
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

Vec diff(const Vec& x, int k) {
    Vec out(x.size(), kNaN);
    for (size_t t = static_cast<size_t>(k); t < x.size(); ++t) out[t] = x[t] - x[t - static_cast<size_t>(k)];
    return out;
}

struct Work {
    const Panel& p;
    const Params& prm;
    size_t T, N, btc = 0, eth = 0;
    Mat lc, ret, vol, beta, resid, adv, age, next;
    std::map<std::pair<int, int>, Mat> scores;                              // factor, parameter
    std::map<std::pair<int, int>, std::vector<std::vector<char>>> members;  // n, age
    Work(const Panel& panel, const Params& params) : p(panel), prm(params), T(panel.rows()), N(panel.coins.size()) {
        for (size_t j = 0; j < N; ++j) {
            if (p.coins[j] == "BTC") btc = j;
            if (p.coins[j] == "ETH") eth = j;
        }
        lc.resize(N);
        ret.resize(N);
        for (size_t j = 0; j < N; ++j) {
            lc[j].resize(T);
            for (size_t t = 0; t < T; ++t) lc[j][t] = std::log(p.close[j][t]);
            ret[j] = diff(lc[j], 1);
        }
        const Vec var = ewmCov(ret[btc], ret[btc], 30, 15);
        for (size_t j = 0; j < N; ++j) {
            Vec sq(T), q(T), a(T), r(T, 0.0);
            double count = ok(p.close[j][0]) ? 1000 : 0;  // listed before the history starts: old enough for all
            for (size_t t = 0; t < T; ++t) {
                const bool has = ok(p.close[j][t]);
                sq[t] = has ? p.rv[j][t] * p.rv[j][t] : kNaN;
                q[t] = p.turnover[j][t] > 0 ? p.turnover[j][t] : kNaN;
                a[t] = count += has;
                if (has && t + 1 < T && ok(p.close[j][t + 1])) r[t] = p.close[j][t + 1] / p.close[j][t] - 1;
            }
            age.push_back(a);
            next.push_back(r);
            Vec v = ewmMean(sq, alphaOfHalflife(20), 7);
            for (double& x : v) x = ok(x) ? std::max(std::sqrt(x), 0.01) : kNaN;
            vol.push_back(v);
            Vec b = ewmCov(ret[j], ret[btc], 30, 15);
            for (size_t t = 0; t < T; ++t) {
                b[t] = b[t] / var[t];
                b[t] = ok(b[t]) ? std::clamp(b[t], 0.2, 2.5) : 1.0;
            }
            beta.push_back(b);
            Vec e(T, kNaN);
            for (size_t t = 1; t < T; ++t) e[t] = ret[j][t] - b[t - 1] * ret[btc][t];
            resid.push_back(e);
            Vec m = rolling(q, 30, 5, median);
            for (double& x : m) x = ok(x) ? x : 0;
            adv.push_back(m);
        }
    }

    const std::vector<std::vector<char>>& universe(int n, int minAge) {
        auto [it, fresh] = members.try_emplace({n, minAge});
        if (!fresh) return it->second;
        it->second.assign(N, std::vector<char>(T, 0));
        std::vector<size_t> in;
        for (size_t t = 0; t < T; ++t) {
            in.clear();
            for (size_t j = 0; j < N; ++j)
                if (ok(p.close[j][t]) && age[j][t] >= minAge && adv[j][t] >= prm.minTurnover) in.push_back(j);
            std::stable_sort(in.begin(), in.end(), [&](size_t a, size_t b) { return adv[a][t] > adv[b][t]; });
            for (size_t k = 0; k < in.size() && k < static_cast<size_t>(n); ++k) it->second[in[k]][t] = 1;
        }
        return it->second;
    }

    const Mat& score(Factor f, int k) {
        auto [it, fresh] = scores.try_emplace({static_cast<int>(f), k});
        if (!fresh) return it->second;
        for (size_t j = 0; j < N; ++j) {
            Vec o(T, kNaN);
            switch (f) {
                case Factor::Carry:
                case Factor::Dcarry: {
                    Vec fs(T);
                    for (size_t t = 0; t < T; ++t) fs[t] = ok(p.close[j][t]) ? p.fund[j][t] : kNaN;
                    o = rolling(fs, k, f == Factor::Carry ? std::max(1, k / 2) : 1, mean);
                    const Vec slow = f == Factor::Dcarry ? rolling(fs, 30, 10, mean) : Vec(T, 0.0);
                    for (size_t t = 0; t < T; ++t) o[t] = -(o[t] - slow[t]);
                    break;
                }
                case Factor::Mom:
                    o = diff(lc[j], k);
                    for (size_t t = 0; t < T; ++t) o[t] /= vol[j][t] * std::sqrt(static_cast<double>(k));
                    break;
                case Factor::Resmom: {
                    o = rolling(resid[j], k, k / 2, sum);
                    const Vec s = rolling(resid[j], k, k / 2, sd);
                    for (size_t t = 0; t < T; ++t) o[t] /= s[t] * std::sqrt(static_cast<double>(k));
                    break;
                }
                case Factor::Hi:
                    o = rolling(lc[j], k, k / 2, maxOf);
                    for (size_t t = 0; t < T; ++t) o[t] = lc[j][t] - o[t];
                    break;
                case Factor::Lowvol: {
                    Vec r(T);
                    for (size_t t = 0; t < T; ++t) r[t] = ok(p.close[j][t]) ? p.rv[j][t] : kNaN;
                    o = rolling(r, k, k / 2, mean);
                    for (double& x : o) x = -x;
                    break;
                }
                case Factor::Clv: {
                    Vec c(T);
                    for (size_t t = 0; t < T; ++t) {
                        const double h = p.high[j][t], l = p.low[j][t];
                        c[t] = h > l ? (2 * p.close[j][t] - h - l) / (h - l) : kNaN;
                    }
                    o = rolling(c, k, k / 2, mean);
                    break;
                }
                case Factor::Smooth: {
                    Vec a(T);
                    for (size_t t = 0; t < T; ++t) a[t] = std::fabs(ret[j][t]);
                    const Vec path = rolling(a, k, k / 2, sum);
                    o = diff(lc[j], k);
                    for (size_t t = 0; t < T; ++t) o[t] /= path[t];
                    break;
                }
            }
            it->second.push_back(std::move(o));
        }
        return it->second;
    }

    // Ranks across the coins in [-1, 1], ties averaged; NaN outside the universe or under 8 coins.
    Mat zrank(const Mat& x, const std::vector<std::vector<char>>& U) const {
        Mat z(N, Vec(T, kNaN));
        std::vector<size_t> in;
        for (size_t t = 0; t < T; ++t) {
            in.clear();
            for (size_t j = 0; j < N; ++j)
                if (U[j][t] && ok(x[j][t])) in.push_back(j);
            const size_t n = in.size();
            if (n < 8) continue;
            std::sort(in.begin(), in.end(), [&](size_t a, size_t b) { return x[a][t] < x[b][t]; });
            for (size_t a = 0; a < n;) {
                size_t b = a;
                while (b < n && x[in[b]][t] == x[in[a]][t]) ++b;
                const double rank = (static_cast<double>(a + 1) + static_cast<double>(b)) / 2;
                for (; a < b; ++a) z[in[a]][t] = (rank - 0.5) / static_cast<double>(n) * 2 - 1;
            }
        }
        return z;
    }

    // Scales a book by the trailing volatility of its own past daily returns, then applies the caps.
    double volTarget(Mat& w, double target, double maxGross, double maxWeight, double maxShort) const {
        Vec net(T, kNaN);
        for (size_t t = 0; t < T; ++t) {
            double g = 0, r = 0;
            for (size_t j = 0; j < N; ++j) {
                g += std::fabs(w[j][t]);
                if (ok(p.close[j][t])) r += w[j][t] * next[j][t];
            }
            if (g > 0) net[t] = r;
        }
        const Vec var = ewmCov(net, net, 30, 20);
        double k = 0;
        for (size_t t = 0; t < T; ++t) {
            const double v = t >= 2 ? std::sqrt(var[t - 2]) * std::sqrt(365.0) : kNaN;
            k = ok(v) ? std::min(target / v, 1e3) : 0;
            double g = 0;
            for (size_t j = 0; j < N; ++j) {
                const double lo = j == btc || j == eth ? -maxWeight : -maxShort;
                w[j][t] = std::clamp(w[j][t] * k, lo, maxWeight);
                g += std::fabs(w[j][t]);
            }
            const double cut = std::min(1.0, maxGross / std::max(g, 1e-9));
            for (size_t j = 0; j < N; ++j) w[j][t] *= cut;
        }
        return k;
    }

    Mat ranksBook(const Config& c) {
        const auto& U = universe(c.n, c.minAge);
        Mat z(N, Vec(T, kNaN));
        for (size_t j = 0; j < N; ++j)
            for (size_t t = 0; t < T; ++t)
                if (U[j][t]) z[j][t] = 0;
        for (const Use& u : c.factors) {
            const Mat r = zrank(score(u.f, u.param), U);
            for (size_t j = 0; j < N; ++j)
                for (size_t t = 0; t < T; ++t)
                    if (U[j][t] && ok(r[j][t])) z[j][t] += u.weight * r[j][t];
        }
        z = zrank(z, U);
        if (c.smooth > 1) {
            for (Vec& x : z) x = ewmMean(x, 2.0 / (c.smooth + 1.0), 1);
            z = zrank(z, U);
        }
        Mat w(N, Vec(T, 0.0));
        for (size_t t = 0; t < T; ++t) {
            double longs = 0, shorts = 0;
            for (size_t j = 0; j < N; ++j) {
                const double x = std::copysign(std::max(std::fabs(z[j][t]) - c.q, 0.0), z[j][t]) / vol[j][t];
                if (!ok(x) || z[j][t] == 0) continue;
                w[j][t] = x;
                (x > 0 ? longs : shorts) += std::fabs(x) * (c.betaNeutral ? beta[j][t] : 1.0);
            }
            for (size_t j = 0; j < N; ++j) w[j][t] = longs > 0 && shorts > 0 ? 0.5 * w[j][t] / (w[j][t] > 0 ? longs : shorts) : 0.0;
        }
        return w;
    }

    Mat trendBook(const Config& c) {
        const auto& U = universe(c.trendN, 60);
        Mat w(N, Vec(T, 0.0));
        for (size_t j = 0; j < N; ++j) {
            for (int L : c.lookbacks) {
                const Vec d = diff(lc[j], L);
                for (size_t t = 0; t < T; ++t) {
                    const double x = std::tanh(d[t] / (vol[j][t] * std::sqrt(static_cast<double>(L))) * 1.5);
                    if (ok(x)) w[j][t] += x;
                }
            }
        }
        for (size_t t = 0; t < T; ++t) {
            int n = 0;
            for (size_t j = 0; j < N; ++j) n += U[j][t];
            for (size_t j = 0; j < N; ++j) {
                double s = w[j][t] / static_cast<double>(c.lookbacks.size());
                if (s <= 0) s *= c.trendShort;
                s = std::clamp(s, -1.0, 1.0) / vol[j][t];
                w[j][t] = U[j][t] && ok(s) ? s / std::max(n, 5) : 0.0;
            }
        }
        return w;
    }
};

std::string dateText(double t) {
    const std::time_t s = static_cast<std::time_t>(t);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &s);
#else
    gmtime_r(&s, &tm);
#endif
    char buf[16];
    std::strftime(buf, sizeof buf, "%Y-%m-%d", &tm);
    return buf;
}

}  // namespace

Book targetWeights(const Panel& p, const Params& prm) {
    Book book;
    auto has = [&](const char* c) { return std::find(p.coins.begin(), p.coins.end(), c) != p.coins.end(); };
    if (p.rows() < 2 || !has("BTC") || !has("ETH")) return book;
    Work k(p, prm);
    Mat total(k.N, Vec(k.T, 0.0));
    auto add = [&](Mat& to, const Mat& x, double share) {
        for (size_t j = 0; j < k.N; ++j)
            for (size_t t = 0; t < k.T; ++t) to[j][t] += share * x[j][t];
    };
    for (const Config& c : kConfigs) {
        Mat w(k.N, Vec(k.T, 0.0));
        if (!c.factors.empty()) {
            Mat x = k.ranksBook(c);
            k.volTarget(x, 0.2, 10, 1, 1);
            add(w, x, 1);
        }
        if (c.trendShare > 0) {
            Mat x = k.trendBook(c);
            k.volTarget(x, 0.2, 10, 1, 1);
            add(w, x, c.trendShare);
        }
        k.volTarget(w, 0.2, 3, 0.25, 0.25);
        add(total, w, 1.0 / static_cast<double>(kConfigs.size()));
    }
    book.scale = k.volTarget(total, prm.targetVol, prm.maxGross, prm.maxWeight, prm.maxShort);
    for (size_t j = 0; j < k.N; ++j) {
        book.weights.push_back(total[j][k.T - 1]);
        book.vol.push_back(k.vol[j][k.T - 1]);
    }
    for (const auto& u : k.universe(100, 30)) book.eligible += u[k.T - 1];
    return book;
}

bool inUniverse(const Instrument& ins) { return echo::inUniverse(ins) && !kNotCrypto.count(ins.base); }

echo::Targets computeTargets(const Panel& p, const std::map<std::string, std::string>& symbols, const Params& prm,
                             const std::set<std::string>& skip) {
    echo::Targets out;
    out.universe = static_cast<int>(p.coins.size());
    if (p.rows() < static_cast<size_t>(kMinDays)) {
        out.error = "not enough history (" + std::to_string(p.rows()) + " days)";
        return out;
    }
    const Book book = targetWeights(p, prm);
    if (book.weights.empty()) {
        out.error = "no data for BTC or ETH";
        return out;
    }
    const size_t last = p.rows() - 1;
    for (size_t j = 0; j < p.coins.size(); ++j) {
        const double w = book.weights[j];
        auto it = symbols.find(p.coins[j]);
        if (std::fabs(w) <= 1e-6 || it == symbols.end() || std::isnan(p.close[j][last])) continue;
        if (skip.count(p.coins[j])) {
            out.skipped.push_back(p.coins[j]);
            continue;
        }
        out.weights[it->second] = w;
        if (book.vol[j] > 0) out.vol[it->second] = book.vol[j];
        out.gross += std::fabs(w);
        out.net += w;
        out.longs += w > 0;
        out.shorts += w < 0;
    }
    out.eligible = book.eligible;
    out.scale = book.scale;
    out.asofTime = p.days.back();
    out.asof = dateText(p.days.back());
    if (out.weights.empty()) out.error = "no positions came out of the data";
    return out;
}

double smallestOrder(const Instrument& ins, double price) {
    if (!(price > 0)) return 0;
    double qty = std::max(ins.minOrderQty, std::max(ins.minNotional, 5.0) * 1.02 / price);
    if (ins.qtyStep > 0) qty = std::ceil(qty / ins.qtyStep - 1e-9) * ins.qtyStep;
    return qty * price;
}

void fitSmallOrders(echo::Targets& t, double money, const std::map<std::string, double>& prices,
                    const std::map<std::string, Instrument>& instruments, const Params& prm) {
    if (money < 100 || !t.error.empty()) return;
    for (const double side : {1.0, -1.0}) {
        struct Small {
            std::string symbol;
            double target, order;
        };
        std::vector<Small> small;
        double left = 0;
        for (const auto& [sym, w] : t.weights) {
            const auto px = prices.find(sym);
            const auto ins = instruments.find(sym);
            if (w * side <= 0 || px == prices.end() || ins == instruments.end()) continue;
            const double order = smallestOrder(ins->second, px->second), target = std::fabs(w) * money;
            if (order <= 0 || target >= order) continue;
            small.push_back({sym, target, order});
            left += target;
        }
        std::stable_sort(small.begin(), small.end(), [](const Small& a, const Small& b) { return a.target > b.target; });
        bool full = false;
        for (const auto& s : small) {
            const bool major = s.symbol == "BTCUSDT" || s.symbol == "ETHUSDT";
            const double cap = (side > 0 || major ? prm.maxWeight : prm.maxShort) * money;
            const bool fits = s.target >= 0.5 * s.order && s.order <= cap * 1.001;
            if (fits && !full) full = left < 0.5 * s.order;
            if (fits && !full) {
                t.weights[s.symbol] = side * s.order * (1 + 1e-9) / money;  // so that rounding down keeps it whole
                left -= s.order;
            } else {
                t.weights.erase(s.symbol);
            }
        }
    }
    t.gross = t.net = 0;
    t.longs = t.shorts = 0;
    for (const auto& [sym, w] : t.weights) {
        t.gross += std::fabs(w);
        t.net += w;
        t.longs += w > 0;
        t.shorts += w < 0;
    }
}

void addCandles(Days& d, const std::vector<Candle>& bars, long today) {
    constexpr double kDay = 86400, kBar = 14400;
    double prevT = -1, prevC = kNaN;
    // The last close of the day before, so the first candle has a return.
    if (!bars.empty() && !d.rows.empty()) {
        auto it = d.rows.lower_bound(static_cast<long>(std::floor(bars.front().t / kDay)));
        if (it != d.rows.begin()) {
            --it;
            prevT = static_cast<double>(it->first) * kDay + kDay - kBar;
            prevC = it->second[5];
        }
    }
    long cur = -1;
    double ss = 0;
    for (const Candle& c : bars) {
        const long day = static_cast<long>(std::floor(c.t / kDay));
        if (day >= today) break;
        auto& r = d.rows[day];
        if (day != cur) {
            r = {kNaN, c.h, c.l, 0, 0, kNaN, 0};
            cur = day;
            ss = 0;
        }
        r[0] = c.c;
        r[1] = std::max(r[1], c.h);
        r[2] = std::min(r[2], c.l);
        r[3] += c.turnover;
        r[6] += 1;
        if (c.t - prevT == kBar && prevC > 0 && c.c > 0) ss += std::pow(std::log(c.c / prevC), 2);
        r[4] = std::sqrt(ss);
        const bool lastOfDay = c.t - static_cast<double>(day) * kDay == kDay - kBar;
        r[5] = lastOfDay ? c.c : kNaN;
        prevT = c.t;
        prevC = c.c;
    }
}

bool everLiquid(const Days& d, double minTurnover, long today) {
    Vec q(static_cast<size_t>(kDays), kNaN);
    for (const auto& [day, r] : d.rows)
        if (day >= today - kDays && day < today && r[3] > 0) q[static_cast<size_t>(day - (today - kDays))] = r[3];
    const Vec m = rolling(q, 30, 5, median);
    return std::any_of(m.begin(), m.end(), [&](double x) { return x >= minTurnover; });
}

Panel makePanel(const std::map<std::string, Days>& coins, long today) {
    Panel p;
    for (long d = today - kDays; d < today; ++d) p.days.push_back(static_cast<double>(d) * 86400.0);
    for (const auto& [base, x] : coins) {
        Mat m(6, Vec(static_cast<size_t>(kDays), kNaN));
        bool any = false;
        for (auto it = x.rows.lower_bound(today - kDays); it != x.rows.end() && it->first < today; ++it) {
            const size_t t = static_cast<size_t>(it->first - (today - kDays));
            for (size_t k = 0; k < 5; ++k) m[k][t] = it->second[k];
            if (it->second[6] < 3) m[0][t] = kNaN;  // under half a day of candles: not a trading day yet
            any = true;
        }
        if (!any) continue;
        if (x.fundFrom >= 0)
            for (size_t t = 0; t < static_cast<size_t>(kDays); ++t) {
                const long day = today - kDays + static_cast<long>(t);
                auto it = x.fund.find(day);
                if (day >= x.fundFrom) m[5][t] = it == x.fund.end() ? 0.0 : it->second;
            }
        p.coins.push_back(base);
        p.close.push_back(m[0]);
        p.high.push_back(m[1]);
        p.low.push_back(m[2]);
        p.turnover.push_back(m[3]);
        p.rv.push_back(m[4]);
        p.fund.push_back(m[5]);
    }
    return p;
}

}  // namespace cw::flow
