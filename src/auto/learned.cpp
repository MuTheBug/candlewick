#include "auto/learned.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

#include "auto/learned_parts.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw::learned {

using namespace parts;

namespace parts {

void Pairs::add(const double* z, const double* live) {
    size_t at = 0;
    for (size_t i = 0; i < n_; ++i) {
        double *__restrict s = s_.data() + at, *__restrict w = w_.data() + at;
        const double zi = z[i], li = live[i], keep = keep_;
        for (size_t j = 0; j <= i; ++j) s[j] = s[j] * keep + zi * z[j];
        for (size_t j = 0; j <= i; ++j) w[j] = w[j] * keep + li * live[j];
        at += i + 1;
    }
}

Vec correlations(const Pairs& p, const std::vector<size_t>& act) {
    constexpr double kShrink = 0.4;
    const size_t n = act.size();
    Vec c(n * n, 1.0), b(n, 0.0), var(n);
    for (size_t i = 0; i < n; ++i) var[i] = p.sum(act[i], act[i]) / std::max(p.weight(act[i], act[i]), 1e-9);
    std::vector<char> known(n * n, 0);
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < i; ++j) {
            const double w = p.weight(act[i], act[j]);
            if (!(w > 30)) continue;
            const double d = std::sqrt(var[i] * var[j]);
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

namespace {

double dot(const double* __restrict a, const double* __restrict b, size_t n) {
    double s[4] = {0, 0, 0, 0};
    size_t i = 0;
    for (; i + 4 <= n; i += 4)
        for (size_t k = 0; k < 4; ++k) s[k] += a[i + k] * b[i + k];
    double rest = 0;
    for (; i < n; ++i) rest += a[i] * b[i];
    return s[0] + s[1] + s[2] + s[3] + rest;
}
// y += v * x
void along(double* __restrict y, double v, const double* __restrict x, size_t n) {
    for (size_t i = 0; i < n; ++i) y[i] += v * x[i];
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
                const double* vj = col(j);
                col(i)[j] = f;
                g = e[j] + vj[j] * f + dot(vj + j + 1, d.data() + j + 1, i - j - 1);
                along(e.data() + j + 1, f, vj + j + 1, i - j - 1);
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
                along(vj + j, -f, e.data() + j, i - j);
                along(vj + j, -g, d.data() + j, i - j);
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
                double* vj = col(j);
                along(vj, -dot(vi, vj, i + 1), d.data(), i + 1);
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
                    double *__restrict a = col(i), *__restrict b = col(i + 1);
                    for (size_t k = 0; k < n; ++k) {
                        const double x = b[k], y = a[k];
                        b[k] = s * y + c * x;
                        a[k] = c * y - s * x;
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

// The Cholesky factor of c less `less` on its diagonal, the lower triangle row by row; false when there is an eigenvalue under that.
bool cholesky(const Vec& c, size_t n, double less, Vec& out) {
    out.assign(n * n, 0.0);
    for (size_t i = 0; i < n; ++i) {
        double* a = out.data() + i * n;
        for (size_t j = 0; j < i; ++j) a[j] = (c[i * n + j] - dot(a, out.data() + j * n, j)) / out[j * n + j];
        const double d = c[i * n + i] - less - dot(a, a, i);
        if (!(d > 1e-12)) return false;
        a[i] = std::sqrt(d);
    }
    return true;
}

}  // namespace

Mended::Mended(Vec c, size_t n, double floor) : n_(n), size_(n, 1.0), sound_(cholesky(c, n, floor, v_)) {
    if (sound_) {
        cholesky(c, n, 0, v_);
        // The factor's inverse in its place, row by row: row i is the i-th unit row less what the rows above explain, over its diagonal.
        Vec row(n);
        for (size_t i = 0; i < n; ++i) {
            double* a = v_.data() + i * n;
            std::fill(row.begin(), row.begin() + static_cast<long>(i), 0.0);
            for (size_t k = 0; k < i; ++k) along(row.data(), -a[k], v_.data() + k * n, k + 1);
            const double d = 1 / a[i];
            for (size_t j = 0; j < i; ++j) a[j] = row[j] * d;
            a[i] = d;
        }
        return;
    }
    v_ = std::move(c);
    eigen(n, v_, d_);
    std::fill(size_.begin(), size_.end(), 0.0);
    for (size_t q = 0; q < n; ++q) {
        d_[q] = std::max(d_[q], floor);
        const double* x = v_.data() + q * n;
        for (size_t i = 0; i < n; ++i) size_[i] += x[i] * x[i] * d_[q];
    }
    for (double& x : size_) x = std::sqrt(x);
}

Vec Mended::inverseDiagonal() const {
    Vec o(n_, 0.0);
    for (size_t q = 0; q < n_; ++q) {
        const double* x = v_.data() + q * n_;
        const double w = sound_ ? 1 : 1 / d_[q];
        for (size_t i = 0; i < (sound_ ? q + 1 : n_); ++i) o[i] += x[i] * x[i] * w;
    }
    for (size_t i = 0; i < n_; ++i) o[i] *= size_[i] * size_[i];
    return o;
}

Vec Mended::inverseTimes(const Vec& x) const {
    Vec o(n_, 0.0), y(n_);
    for (size_t i = 0; i < n_; ++i) y[i] = x[i] * size_[i];
    for (size_t q = 0; q < n_; ++q) {
        const size_t k = sound_ ? q + 1 : n_;
        const double* v = v_.data() + q * n_;
        along(o.data(), dot(v, y.data(), k) * (sound_ ? 1 : 1 / d_[q]), v, k);
    }
    for (size_t i = 0; i < n_; ++i) o[i] *= size_[i];
    return o;
}

Vec Mended::matrix(Vec c, size_t n, double floor) {
    Vec v;
    if (cholesky(c, n, floor, v)) return c;
    Vec d;
    v = c;
    eigen(n, v, d);
    for (size_t q = 0; q < n; ++q) {
        if (d[q] >= floor) continue;
        const double* x = v.data() + q * n;
        for (size_t i = 0; i < n; ++i) along(c.data() + i * n, (floor - d[q]) * x[i], x, n);
    }
    for (size_t i = 0; i < n; ++i) d[i] = std::sqrt(c[i * n + i]);
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < n; ++j) c[i * n + j] /= d[i] * d[j];
    return c;
}

bool fits(const Market& m) {
    const size_t n = m.hours(), days = (n + 23) / 24;
    int majors = 0;
    if (m.at <= 0 || n < static_cast<size_t>(kDays) * 24 || std::fabs(m.at / 3600 - std::floor(m.at / 3600 + 0.5)) > 1e-6) return false;
    for (const Coin& k : m.coins) {
        for (const auto* x : {&k.close, &k.high, &k.low, &k.turnover, &k.funding, &k.interest, &k.accounts})
            if (x->size() != n) return false;
        if (k.premium.size() != n / kBar || k.member.size() != days || k.adv.size() != days) return false;
        majors += k.base == "BTC" || k.base == "ETH";
    }
    return majors == 2;
}

}  // namespace parts

const char* readingName(size_t i) { return i < kNames.size() ? kNames[i] : ""; }

std::vector<std::vector<float>> readingsNow(const Market& m) {
    std::vector<std::vector<float>> x(m.coins.size());
    if (!fits(m)) return {};
    const Table t = readings(m, Tide(m), m.hours() - (m.barOpen() ? 2 : 1), m.hours());
    const Table::Hour& now = t.hours.back();
    for (size_t q = 0; q < now.coin.size(); ++q) x[now.coin[q]].assign(now.row[q], now.row[q] + kReadings);
    return x;
}

// ---- The memory.

namespace {

constexpr char kMagic[] = "CWMADE02";
constexpr size_t kChunk = 96;    // hours worked out at a time, to stay small
constexpr long kSettled = 6;     // hours after which a coin's missing hours are taken as they are
// Open interest and accounts still look like the numbers learned from: this much of them known, the forecasts this much
// alike, this many readings odd (strategy/learn3.py, looks).
constexpr double kKnown = 0.8, kAlike = 0.7;
constexpr int kOdd = 3;

// ---- Learning as it goes (strategy/learn3.py, learning).
constexpr long kEvery = 4;    // it learns from the coins looked at in every fourth hour:
constexpr long kLate = 2;     // the trees so many hours after the end of what they forecast,
constexpr long kBehind = 28;  // the networks, which forecast up to a day, so many hours after the forecast
constexpr size_t kGap = 72;   // hours for which a coin's last price stands in when there is none

// What became of the coins looked at in hour i in the hours after it, from close to close: their moves beyond the market, less
// the funding they paid, in usual sizes. NaN where that is not known.
std::vector<float> became(const Market& m, const Table::Hour& h, size_t i, int hours) {
    const auto reading = [](const char* name) { return static_cast<size_t>(std::find_if(kNames.begin(), kNames.end(), [&](const char* s) { return !std::strcmp(s, name); }) - kNames.begin()); };
    static const size_t beta = reading("beta"), volatility = reading("volatility");
    const size_t end = i + static_cast<size_t>(hours);
    Vec y(h.coin.size(), kNaN);
    double sum = 0, n = 0;
    for (size_t q = 0; q < y.size(); ++q) {
        const Coin& k = m.coins[h.coin[q]];
        if (std::isnan(k.close[i]) || end >= k.close.size()) continue;
        size_t last = end;
        while (std::isnan(k.close[last]) && end - last < kGap) --last;  // hour i has one
        y[q] = static_cast<double>(k.close[last]) / k.close[i] - 1;
        for (size_t t = i + 1; t <= end; ++t)
            if (ok(k.funding[t])) y[q] -= k.funding[t];
        if (!ok(y[q])) continue;
        sum += y[q];
        ++n;
    }
    std::vector<float> out(y.size());
    for (size_t q = 0; q < y.size(); ++q) {
        const double b = h.row[q][beta], usual = std::exp(static_cast<double>(h.row[q][volatility])) * std::sqrt(static_cast<double>(hours));
        out[q] = static_cast<float>(std::clamp((y[q] - (ok(b) ? b : 1.0) * sum / n) / usual, -4.0, 4.0));
    }
    return out;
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
    double value() const {
        const double d = (xx - x * x / n) * (yy - y * y / n);
        return n > 1 && d > 0 ? (xy - x * y / n) / std::sqrt(d) : 0.0;
    }
};

// How the coins moved together before 00:00 of each day worked out again (strategy/rounds/z16.py, hourly): their hourly
// moves in usual sizes, half of the weight on the last 5 days.
constexpr double kDayFade = 120, kDayFloor = 0.05;
constexpr size_t kDayHours = 60 * 24;

struct Moves {  // of a coin, hour by hour from `from` on
    size_t from;
    std::vector<char> live;
    Vec z;
    Moves(const Coin& k, const Vec& vol, size_t since) : from(since), live(k.close.size() - from, 0), z(live.size(), 0.0) {
        const Vec c = closes(k, 9);
        for (size_t i = std::max<size_t>(from, 1); i < c.size(); ++i) {
            const double x = std::log(c[i] / c[i - 1]) / (vol[i - 1] / std::sqrt(24.0));
            if (std::isnan(k.close[i]) || !std::isfinite(x)) continue;
            live[i - from] = 1;
            z[i - from] = std::clamp(x, -5.0, 5.0);
        }
    }
};

// The trading side of a coin: daily volatility and beta to Bitcoin, both from 4-hour bars, known from their close on.
Vec barReturns(const Coin& k) {
    const Vec c = closes(k, 6);
    Vec r(c.size() / kBar, kNaN);
    for (size_t b = 1; b < r.size(); ++b) {
        const size_t i = b * kBar + kBar - 1;
        if (!std::isnan(k.close[i])) r[b] = std::log(c[i]) - std::log(c[i - kBar]);
    }
    return r;
}
Vec volatility(const Vec& bars, size_t n) {
    Vec sq(bars.size()), out(n, kNaN);
    for (size_t b = 0; b < bars.size(); ++b) sq[b] = bars[b] * bars[b];
    const Vec var = series::ewmMean(sq, series::alphaOfHalflife(120), 42);
    for (size_t i = kBar - 1; i < n; ++i)
        if (const double x = var[(i + 1) / kBar - 1]; ok(x)) out[i] = std::max(std::sqrt(x * 6), 0.01);
    return out;
}

}  // namespace

uint16_t Memory::number(const std::string& base) {
    const auto [it, fresh] = numbers_.try_emplace(base, static_cast<uint16_t>(names_.size()));
    if (fresh) names_.push_back(base);
    return it->second;
}

void Memory::load(const Engines& engines) {
    loaded_ = true;
    const std::array<const Models*, 2> models = {engines.full.get(), engines.plain.get()};
    for (size_t k = 0; k < 2; ++k) minds_[k] = models[k]->fitted();
    if (path_.empty()) return;
    const auto bytes = readFile(path_);
    if (!bytes) return;
    const std::string& b = *bytes;
    size_t at = 0;
    bool fine = true;
    const auto get = [&](auto v) {
        if (!fine || b.size() - at < sizeof v) {
            fine = false;
            return decltype(v){};
        }
        std::memcpy(&v, b.data() + at, sizeof v);
        at += sizeof v;
        return v;
    };
    const auto text = [&] {
        const uint32_t n = get(uint32_t{});
        if (!fine || b.size() - at < n) {
            fine = false;
            return std::string();
        }
        at += n;
        return b.substr(at - n, n);
    };
    const auto column = [&](auto& v, size_t n) {
        const size_t size = n * sizeof v[0];
        if (!fine || b.size() - at < size) {
            fine = false;
            return;
        }
        v.resize(n);
        std::memcpy(v.data(), b.data() + at, size);
        at += size;
    };
    if (b.compare(0, sizeof kMagic, std::string(kMagic, sizeof kMagic)) != 0) return;
    at = sizeof kMagic;
    if (text() != of_) return;
    const uint32_t names = get(uint32_t{});
    for (uint32_t i = 0; i < names && fine; ++i) number(text());
    const uint32_t hours = get(uint32_t{});
    for (uint32_t i = 0; i < hours && fine; ++i) {
        const long hour = static_cast<long>(get(int64_t{}));
        Made& x = made_[hour];
        const uint32_t n = get(uint32_t{}), looks = get(uint32_t{});
        x.known = get(float{});
        column(x.coin, n);
        column(x.full, n);
        column(x.plain, n);
        column(x.middle, looks);
        column(x.width, looks);
        for (const uint16_t c : x.coin) fine = fine && c < names_.size();
    }
    for (Mind& x : minds_) {
        x.at = static_cast<long>(get(int64_t{}));
        x.steps = get(uint32_t{});
        column(x.leaves, x.leaves.size());
        for (auto* v : {&x.weights, &x.slope, &x.size}) column(*v, v->size());
    }
    if (get(uint32_t{}) != 0x40045 || !fine || at != b.size()) {
        made_.clear();
        names_.clear();
        numbers_.clear();
        for (size_t k = 0; k < 2; ++k) minds_[k] = models[k]->fitted();
    }
}

void Memory::save() const {
    if (path_.empty()) return;
    std::string out(kMagic, sizeof kMagic);
    const auto put = [&](const auto& v) { out.append(reinterpret_cast<const char*>(&v), sizeof v); };
    const auto column = [&](const auto& v) { out.append(reinterpret_cast<const char*>(v.data()), v.size() * sizeof v[0]); };
    const auto text = [&](const std::string& s) {
        put(static_cast<uint32_t>(s.size()));
        out += s;
    };
    text(of_);
    put(static_cast<uint32_t>(names_.size()));
    for (const auto& x : names_) text(x);
    put(static_cast<uint32_t>(made_.size()));
    for (const auto& [hour, x] : made_) {
        put(static_cast<int64_t>(hour));
        put(static_cast<uint32_t>(x.coin.size()));
        put(static_cast<uint32_t>(x.middle.size()));
        put(x.known);
        column(x.coin);
        column(x.full);
        column(x.plain);
        column(x.middle);
        column(x.width);
    }
    for (const Mind& x : minds_) {
        put(static_cast<int64_t>(x.at));
        put(x.steps);
        for (const auto* v : {&x.leaves, &x.weights, &x.slope, &x.size}) column(*v);
    }
    put(static_cast<uint32_t>(0x40045));  // written whole
    if (!writeFile(path_, out)) logWarn("could not save " + path_);
}

std::shared_ptr<const Forecasts> forecasts(const Market& m, const Engines& engines, Memory& memory, const std::string& host, bool whole,
                                           const std::atomic<bool>* cancel, const std::function<void(double)>& progress) {
    if (!fits(m) || !engines) return nullptr;
    const size_t N = m.coins.size(), n = m.hours(), rows = decisions(m), row0 = n - rows;
    const long hour0 = m.first() + static_cast<long>(row0) + 1;  // the first decision, in hours since 1970
    const auto stop = [&] { return cancel && cancel->load(); };
    const std::string of = host + " " + std::to_string(engines.full->mark()) + " " + std::to_string(engines.plain->mark());
    if (!memory.loaded_ || memory.of_ != of) {
        memory = Memory(memory.path_);
        memory.of_ = of;
        memory.load(engines);
    }
    memory.made_.erase(memory.made_.begin(), memory.made_.lower_bound(hour0));
    memory.made_.erase(memory.made_.upper_bound(hour0 + static_cast<long>(rows) - 1), memory.made_.end());
    memory.days_.erase(memory.days_.begin(), memory.days_.lower_bound(hour0 / 24));

    auto out = std::make_shared<Forecasts>();
    // The hours it has no forecasts for.
    const auto hourOf = [&](size_t i) { return m.first() + static_cast<long>(i) + 1; };  // of the decision after the i-th hour
    std::vector<size_t> missing;
    for (size_t g = 0; g < rows; ++g)
        if (!memory.made_.count(hour0 + static_cast<long>(g))) missing.push_back(row0 + g);
    out->made = missing.size();
    // What is made while the data is not whole is not kept, nor what is learned then: both are made again next time.
    const auto passing = [&](size_t i) { return !whole && hourOf(i) > hour0 + static_cast<long>(rows) - 1 - kSettled; };
    struct Forget {
        std::map<long, Memory::Made>& made;
        std::vector<long> hours;
        ~Forget() {
            for (const long hour : hours) made.erase(hour);
        }
    } forget{memory.made_, {}};
    const std::array<const Models*, 2> models = {engines.full.get(), engines.plain.get()};
    std::array<Mind, 2> minds = memory.minds_;
    if (!missing.empty()) {
        const Tide tide(m);
        for (size_t a = 0; a < missing.size();) {
            size_t b = a + 1;
            while (b < missing.size() && missing[b] < missing[a] + kChunk && passing(missing[b]) == passing(missing[a])) ++b;
            // The lessons of these hours are about coins looked at up to kBehind hours before.
            const long last = hourOf(missing[b - 1]);
            const auto next = [&](const Mind& x) { return std::max(x.at + 1, hour0); };  // the first hour whose lessons it has not had
            size_t from = missing[a];
            for (const Mind& x : minds)
                if (next(x) <= last) from = std::min(from, static_cast<size_t>(next(x) - kBehind - m.first() - 1));
            if (m.barOpen() && missing[b - 1] + 1 == n) from = std::min(from, n - 2);
            const Table t = readings(m, tide, from, missing[b - 1] + 1, cancel);
            if (stop()) return nullptr;
            const auto at = [&](long hour) { return static_cast<size_t>(hour - m.first() - 1); };
            // The trees and the networks of both sets of models, each hour by hour: first what it learns then, then what it says.
            std::array<std::vector<Vec>, 4> said;
            together(4, [&](size_t q) {
                const Models& model = *models[q / 2];
                Mind& mind = minds[q / 2];
                const bool trees = q % 2 == 0;
                long hour = next(mind);
                for (size_t i = a; i < b && !stop(); ++i) {
                    for (; hour <= hourOf(missing[i]); ++hour) {
                        if (trees) {
                            for (const int h : model.lessons())
                                if (const long of = hour - h - kLate; of % kEvery == 0) model.teachTrees(h, t.hours[at(of) - t.from].row, became(m, t.hours[at(of) - t.from], at(of), h), mind);
                        } else if (const long of = hour - kBehind; of % kEvery == 0) {
                            std::vector<std::vector<float>> y;
                            for (const int h : model.outcomes()) y.push_back(became(m, t.hours[at(of) - t.from], at(of), h));
                            model.teachNetworks(t.hours[at(of) - t.from].row, y, mind);
                        }
                    }
                    const auto& row = t.hours[missing[i] - t.from].row;
                    said[q].push_back(trees ? model.trees(row, mind) : model.networks(row, mind));
                }
            }, cancel);
            if (stop()) return nullptr;
            for (size_t k = 0; k < 2; ++k) {
                minds[k].at = std::max(minds[k].at, last);
                if (!minds[k].sound()) {  // it cannot be, but then rather without what was learned
                    logWarn("the learned engine starts again from its models as they were fitted");
                    minds[k] = models[k]->fitted();
                    minds[k].at = last;
                }
            }
            std::vector<Memory::Made> made(b - a);
            together(b - a, [&](size_t q) {
                const Table::Hour& h = t.hours[missing[a + q] - t.from];
                Memory::Made& x = made[q];
                for (size_t r = 0; r < h.row.size(); ++r) {
                    x.full.push_back(static_cast<float>(said[0][q][r] + said[1][q][r]));
                    x.plain.push_back(static_cast<float>(said[2][q][r] + said[3][q][r]));
                }
                engines.full->look(h.row, x.middle, x.width);
                static const size_t oi = static_cast<size_t>(std::find_if(kNames.begin(), kNames.end(), [](const char* s) { return !std::strcmp(s, "open interest 1h"); }) - kNames.begin());
                static const size_t ls = static_cast<size_t>(std::find_if(kNames.begin(), kNames.end(), [](const char* s) { return !std::strcmp(s, "accounts long"); }) - kNames.begin());
                double known = 0;
                for (const float* r : h.row) known += ok(r[oi]) && ok(r[ls]);
                x.known = static_cast<float>(known / static_cast<double>(std::max<size_t>(1, h.row.size())));
            }, cancel);
            if (stop()) return nullptr;
            for (size_t q = 0; q < made.size(); ++q) {
                const long hour = hourOf(missing[a + q]);
                for (const size_t j : t.hours[missing[a + q] - t.from].coin) made[q].coin.push_back(memory.number(m.coins[j].base));
                if (passing(missing[a + q])) forget.hours.push_back(hour);
                memory.made_[hour] = std::move(made[q]);
            }
            if (!passing(missing[a])) memory.minds_ = minds;
            a = b;
            if (progress) progress(static_cast<double>(a) / static_cast<double>(missing.size()) * 0.9);
        }
    }
    out->steps = minds[0].steps;

    // The forecasts as columns of the market, and what open interest and accounts look like.
    std::vector<long> column(memory.names_.size(), -1);
    for (size_t j = 0; j < N; ++j)
        if (const auto it = memory.numbers_.find(m.coins[j].base); it != memory.numbers_.end()) column[it->second] = static_cast<long>(j);
    out->full.assign(N, std::vector<float>(rows, static_cast<float>(kNaN)));
    out->plain = out->full;
    Likeness like;
    double known = 0;
    Vec middle(engines.full->looks(), 0.0), width = middle, counted = middle;
    for (const auto& [hour, x] : memory.made_) {
        const auto g = static_cast<size_t>(hour - hour0);
        known += x.known / static_cast<double>(memory.made_.size());
        for (size_t q = 0; q < x.coin.size(); ++q) {
            like.add(x.full[q], x.plain[q]);
            if (const long j = column[x.coin[q]]; j >= 0) {
                out->full[static_cast<size_t>(j)][g] = x.full[q];
                out->plain[static_cast<size_t>(j)][g] = x.plain[q];
            }
        }
        for (size_t i = 0; i < std::min(middle.size(), x.middle.size()); ++i)
            if (ok(x.middle[i])) {
                middle[i] += x.middle[i];
                width[i] += x.width[i];
                ++counted[i];
            }
    }
    for (size_t i = 0; i < middle.size(); ++i) {
        middle[i] /= counted[i];
        width[i] /= counted[i];
    }
    Crowd& w = out->crowd;
    w.known = known;
    w.alike = like.value();
    w.odd = engines.full->odd(middle, width);
    w.used = w.known >= kKnown && w.alike >= kAlike && w.odd <= kOdd;

    // The correlations of each day.
    const size_t days = (rows - 1) / 24 + 1;
    out->days.resize(days);
    std::vector<size_t> todo;
    std::vector<std::vector<std::string>> names(days);
    std::vector<char> needed(N, 0);
    for (size_t j = 0; j < N; ++j) {
        const Coin& k = m.coins[j];
        const Vec close = closes(k, 6);
        for (size_t d = 0; d < days; ++d) {
            const size_t t = row0 + d * 24;
            bool any = false;
            for (size_t i = t; i < std::min(t + 24, n) && !any; ++i) any = in(k.member, i / 24) && ok(close[i]);
            if (!any) continue;
            out->days[d].coin.push_back(j);
            names[d].push_back(k.base);
        }
    }
    for (size_t d = 0; d < days; ++d) {
        const auto it = memory.days_.find(hour0 / 24 + static_cast<long>(d));
        if (it != memory.days_.end() && it->second.coins == names[d]) {
            out->days[d].c = it->second.c;
            continue;
        }
        todo.push_back(d);
        for (const size_t j : out->days[d].coin) needed[j] = 1;
    }
    if (!todo.empty()) {
        const auto since = [&](size_t d) { return std::max(row0 + d * 24, kDayHours) - kDayHours; };  // the first hour its correlations look at
        std::vector<std::unique_ptr<Moves>> moves(N);
        together(N, [&](size_t j) {
            if (needed[j]) moves[j] = std::make_unique<Moves>(m.coins[j], volatility(barReturns(m.coins[j]), n), since(todo.front()));
        }, cancel);
        if (stop()) return nullptr;
        together(todo.size(), [&](size_t q) {
            Together& day = out->days[todo[q]];
            const size_t t = row0 + todo[q] * 24, c = day.coin.size();
            std::vector<float> all(c * c, 0.f);
            if (c > 4) {
                Pairs pairs(c, kDayFade);
                Vec z(c), live(c);
                for (size_t i = since(todo[q]); i <= t; ++i) {
                    for (size_t a = 0; a < c; ++a) {
                        const Moves& k = *moves[day.coin[a]];
                        z[a] = k.z[i - k.from];
                        live[a] = k.live[i - k.from];
                    }
                    pairs.add(z.data(), live.data());
                }
                std::vector<size_t> act(c);
                for (size_t a = 0; a < c; ++a) act[a] = a;
                Vec x = Mended::matrix(correlations(pairs, act), c, kDayFloor);
                for (size_t a = 0; a < c; ++a) x[a * c + a] = 0;
                all.assign(x.begin(), x.end());
            }
            day.c = std::make_shared<const std::vector<float>>(std::move(all));
        }, cancel);
        if (stop()) return nullptr;
        for (const size_t d : todo) memory.days_[hour0 / 24 + static_cast<long>(d)] = {names[d], out->days[d].c};
    }
    for (const long hour : forget.hours) memory.made_.erase(hour);
    if (!missing.empty()) memory.save();
    if (progress) progress(1);
    return out;
}

// ---- The optimiser.

Limits limitsFor(double targetVol) {
    Limits l;
    // The caps move with it, so every level is the same book in another size. With fixed caps more risk only bends it
    // out of shape, and at half the risk one short could still cost as much as at the normal one (strategy/rounds/z58.py).
    // They stop at Max: 10 times its money is as much as an account can carry through a crash. From there on they hold it
    // back most of the time, and the price decides what has to go (strategy/PROTOCOL19.md, strategy/rounds/f1.py).
    const double size = std::min(targetVol, kMaxVol) / l.targetVol;
    l.pricePace = targetVol > kMaxVol - 1e-6 ? 0.02 : 0;
    l.targetVol = targetVol;
    l.maxGross *= size;
    l.maxWeight *= size;
    l.maxShort *= size;
    return l;
}

namespace {

constexpr double kFee = 5.5e-4;                    // as tested: strategy/rounds/z41.py, FROZEN; the hurdle for trades: strategy/PROTOCOL23.md
constexpr double kBook = 0.2, kHurdle = 1.1, kRisk = 20, kCommon = 0.7;
constexpr double kUsual = 0.65, kLeast = 0.4, kMost = 2.0, kHold = 24;  // expected Sharpe ratio of a day at its usual risk; least and most risk; hours to half the weight
constexpr double kBookVol = 0.40;                  // the daily book's own volatility
constexpr double kFirst = 1.75;                    // the tested book's usual size for its yearly volatility: 0.7 at 40%
constexpr double kDearest = 2;                     // the highest price on a dollar held, in usual forecasts

// The position with the lowest unit x^2 / 2 - hope x + pays |x - held| + price |x|: from `held` as far as moving on pays
// for the trade, with a price on its size.
double bestPosition(double hope, double unit, double pays, double price, double held) {
    if (!(price > 0)) return std::clamp(held, (hope - pays) / unit, (hope + pays) / unit);
    if (held == 0) {
        const double left = std::fabs(hope) - price - pays;
        return left > 0 ? std::copysign(left / unit, hope) : 0.0;
    }
    const double side = held > 0 ? 1 : -1, h = hope * side, now = std::fabs(held);  // seen from its side
    if (const double more = (h - price - pays) / unit; more > now) return side * more;
    const double less = (h - price + pays) / unit;
    if (less >= now) return held;
    if (less > 0) return side * less;
    return side * std::min(0.0, (h + price + pays) / unit);  // none, or over to the other side
}

// The volatility of a book's own profit, one 4-hour bar at a time: pandas ewm(halflife 30 days).std().
struct Spread {
    double mean = 0, cov = 0, sw = 0, sw2 = 0, w = 0;
    int n = 0;
    void add(double x) {
        static const double keep = 1 - series::alphaOfHalflife(180);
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
        return n >= 120 && den > 0 ? std::sqrt(num / den * cov) * std::sqrt(365.0 * 6) : kNaN;
    }
    double scale(double target) const {
        const double v = yearly();
        return v > 0 ? std::min(target / v, 1e3) : 0.0;
    }
};
// The profit of a stretch of 4 hours, from one mark to the next.
struct Profit {
    double now = 0;
    bool on = false;  // it held something
    // What it came to, NaN when it held nothing; then from the start again.
    double close() {
        const double x = on ? now : kNaN;
        now = 0;
        on = false;
        return x;
    }
};
// The volatility of such profits, some of the last ones left out (as tested).
template <size_t kLeft>
struct Risk {
    Spread spread;
    std::array<double, kLeft> last;  // the latest first
    Risk() { last.fill(kNaN); }
    void add(double x) {
        if (ok(last.back())) spread.add(last.back());
        std::rotate(last.begin(), last.end() - 1, last.end());
        last.front() = x;
    }
};

// What trading a coin takes, for each decision worked out again.
struct Side {
    std::vector<char> live, traded;
    Vec vol, beta, cost;
    Vec move, net;  // of its price until the next hour, and less the funding paid then
};

}  // namespace

Decision decide(const Market& m, const Forecasts& f, const std::vector<std::vector<double>>& book, const Limits& lim) {
    Decision d;
    const size_t N = m.coins.size();
    if (!fits(m) || f.full.size() != N || f.plain.size() != N || book.size() != static_cast<size_t>(kBack) + 1) return d;
    const size_t n = m.hours(), rows = decisions(m), row0 = n - rows;
    if (f.days.size() != (rows - 1) / 24 + 1 || (N && f.full[0].size() != rows)) return d;
    for (const auto& x : book)
        if (x.size() != N) return d;
    const std::vector<std::vector<float>>& p = f.crowd.used ? f.full : f.plain;

    std::vector<char> major(N, 0);
    std::vector<Side> side(N);
    size_t btc = N;
    for (size_t j = 0; j < N; ++j) {
        major[j] = m.coins[j].base == "BTC" || m.coins[j].base == "ETH";
        if (m.coins[j].base == "BTC") btc = j;
    }
    const Vec lead = barReturns(m.coins[btc]), leadVar = series::ewmCov(lead, lead, 180, 90);
    together(N, [&](size_t j) {
        const Coin& k = m.coins[j];
        Side& s = side[j];
        const Vec bars = barReturns(k), vol = volatility(bars, n), cov = series::ewmCov(bars, lead, 180, 90), c = closes(k, 6);
        const auto known = [](double x) { return ok(x) ? x : 0.0; };
        for (size_t i = row0; i < n; ++i) {
            const double beta = cov[(i + 1) / kBar - 1] / leadVar[(i + 1) / kBar - 1], adv = k.adv[i / 24];
            s.live.push_back(ok(c[i]) && ok(vol[i]));
            s.traded.push_back(in(k.member, i / 24) && ok(c[i]) && adv >= kTraded);
            s.vol.push_back(ok(vol[i]) ? vol[i] : 1.0);
            s.beta.push_back(ok(beta) ? std::clamp(beta, 0.2, 2.5) : 1.0);
            s.cost.push_back(kFee + std::clamp(3e-4 * std::sqrt(1e8 / std::max(adv, 1e4)), 1e-4, 50e-4));
            s.move.push_back(i + 1 < n ? known(c[i + 1] / c[i] - 1) : 0.0);
            s.net.push_back(s.move.back() - (i + 1 < n ? known(k.funding[i + 1]) : 0.0));
        }
        if (ok(vol[n - 1])) return;
        s.vol.back() = 1.0;
    });

    // The last 60 days again, from no positions. Of each hour: what the forecasts expect of a coin, less what of it is a
    // bet on Bitcoin; the daily book, put into the units of what the forecasts alone would hold; then coin by coin the
    // position from which moving further would not pay for the trade, the risk it shares with all others counted; and the
    // whole sized by how it has moved lately and by what it expects for its risk now.
    const double g = kRisk, away = kHurdle * (1 - kBook), fadeS = series::alphaOfHalflife(kHold);
    Vec w(N, 0.0), mu(N), want(N);
    std::vector<char> can(N), may(N);
    Profit own, wish;
    Risk<2> ownRisk;
    Risk<1> wishRisk;
    double k0 = 0, risk = 1, s1 = 0, s0 = 0, wishScale = 0;
    double usual = 0;                         // the size of a forecast, on average over the coins, slowly followed
    const Together* day = nullptr;
    std::vector<size_t> coin;                 // the coins of the day, then those it holds or the book wants besides
    std::vector<long> place(N, -1);
    Vec c, a, b, cw, cy, u, hope, start;      // by their place among these
    for (size_t t = 0; t < rows; ++t) {
        const bool mark = (row0 + t + 1) % kBar == 0;
        // What is forecast now, without the bet on Bitcoin.
        double num = 0, den = 0;
        int count = 0;
        for (size_t j = 0; j < N; ++j) {
            const Side& s = side[j];
            count += s.traded[t];
            can[j] = s.traded[t] && s.live[t] && ok(p[j][t]);
            mu[j] = can[j] ? p[j][t] * s.vol[t] : 0.0;
            if (!can[j]) continue;
            const double q = s.beta[t] / (s.vol[t] * s.vol[t]);
            num += q * mu[j];
            den += q * s.beta[t];
        }
        const double bet = num / std::max(den, 1e-12);
        for (size_t j = 0; j < N; ++j)
            if (can[j]) mu[j] -= bet * side[j].beta[t];
        if (mark) {
            // The units of the forecasts: what they alone would make in the hour after each mark.
            wishRisk.add(wish.close());
            wishScale = wishRisk.spread.scale(kBookVol);
            for (size_t j = 0; j < N; ++j)
                if (can[j] && mu[j] != 0) {
                    wish.now += mu[j] / (g * side[j].vol[t] * side[j].vol[t]) * side[j].net[t];
                    wish.on = true;
                }
            ownRisk.add(own.close());
            k0 = ownRisk.spread.scale(lim.targetVol);
        }
        const auto& today = book[(row0 + t + 1) / 24 - static_cast<size_t>(kDays - kBack)];
        double sizes = 0;
        int sized = 0;
        for (size_t j = 0; j < N; ++j) {
            want[j] = wishScale > 0 ? today[j] / wishScale : 0.0;
            may[j] = (can[j] || want[j] != 0) && side[j].live[t];
            if (!may[j]) w[j] = 0;
            else if (mu[j] != 0) {
                sizes += std::fabs(mu[j]);
                ++sized;
            }
        }
        if (sized > 0) usual += (usual > 0 ? 0.01 : 1.0) * (sizes / sized - usual);
        const double rent = d.price * usual;  // what a dollar held for a day has to earn beyond the rest

        // The coins in play, and how they move together.
        const Together& now = f.days[t / 24];
        bool fresh = &now != day;
        for (size_t j = 0; j < N && !fresh; ++j) fresh = place[j] < 0 && (may[j] || w[j] != 0);
        if (fresh) {
            day = &now;
            coin = now.coin;
            std::fill(place.begin(), place.end(), -1);
            for (size_t i = 0; i < coin.size(); ++i) place[coin[i]] = static_cast<long>(i);
            for (size_t j = 0; j < N; ++j)
                if (place[j] < 0 && (may[j] || w[j] != 0)) {
                    place[j] = static_cast<long>(coin.size());
                    coin.push_back(j);
                }
            const size_t C = coin.size(), D = now.coin.size();
            c.assign(C * C, 0.0);
            for (size_t i = 0; i < D; ++i) std::copy(now.c->begin() + static_cast<long>(i * D), now.c->begin() + static_cast<long>((i + 1) * D), c.begin() + static_cast<long>(i * C));
            for (Vec* x : {&a, &b, &cw, &cy, &u, &hope, &start}) x->assign(C, 0.0);
        }
        const size_t C = coin.size();
        double k = k0 * risk;
        // Its own risk is known after 20 days. Without limits until then, one coin jumping in those days would make the
        // book look riskier, and keep it smaller, for weeks (strategy/rounds/z65.py).
        const double most = 1 / (k > 0 ? k : kFirst * lim.targetVol * risk), shorts = lim.maxShort * std::sqrt(100.0 / std::max(count, 1));
        for (size_t i = 0; i < C; ++i) {
            a[i] = w[coin[i]] * side[coin[i]].vol[t];
            b[i] = want[coin[i]] * side[coin[i]].vol[t];
        }
        std::fill(cw.begin(), cw.end(), 0.0);
        std::fill(cy.begin(), cy.end(), 0.0);
        for (size_t i = 0; i < C; ++i) {
            if (a[i] != 0) along(cw.data(), kCommon * a[i], c.data() + i * C, C);
            if (b[i] != 0) along(cy.data(), kCommon * b[i], c.data() + i * C, C);
        }
        for (size_t i = 0; i < C; ++i) {
            const size_t j = coin[i];
            u[i] = a[i] + cw[i];  // the risk of what it holds as the coin sees it
            hope[i] = (1 - kBook) * mu[j] + kBook * g * side[j].vol[t] * (b[i] + cy[i]);
            start[i] = w[j];
        }
        for (int sweep = 0; sweep < 60; ++sweep) {
            double big = 0;
            for (size_t i = 0; i < C; ++i) {
                const size_t j = coin[i];
                if (!may[j]) continue;
                const double vol = side[j].vol[t], unit = g * vol * vol, h = hope[i] - g * vol * (u[i] - w[j] * vol), pays = away * side[j].cost[t];
                double x = bestPosition(h, unit, pays, rent, start[i]);
                x = std::min(std::max(x, -(major[j] ? lim.maxWeight : shorts) * most), lim.maxWeight * most);
                const double step = x - w[j];
                if (step == 0) continue;
                big = std::max(big, std::fabs(step) * vol);
                w[j] = x;
                along(u.data(), kCommon * vol * step, c.data() + i * C, C);
                u[i] += step * vol;
            }
            if (big < 1e-6) break;
        }
        // What it expects of all this for a day, over the risk of a day.
        double expected = 0, var = 0;
        for (size_t i = 0; i < C; ++i) {
            const size_t j = coin[i];
            const double x = w[j] * side[j].vol[t];
            expected += w[j] * mu[j];
            var += x * (x + (u[i] - x) / kCommon);
        }
        if (var > 0) {
            s1 += fadeS * (expected / std::sqrt(var) - s1);
            s0 += fadeS * (1 - s0);
            d.expected = s1 / s0;
            risk = std::clamp(std::max(d.expected, 0.0) / kUsual, kLeast, kMost);
        }
        k = k0 * risk;
        double gross = 0;
        for (size_t j = 0; j < N; ++j) gross += std::fabs(std::clamp(w[j] * k, major[j] ? -lim.maxWeight : -shorts, lim.maxWeight));
        if (k > 0) d.price = std::clamp(d.price + lim.pricePace * (gross / lim.maxGross - 1), 0.0, kDearest);
        const double cut = std::min(1.0, lim.maxGross / std::max(gross, 1e-9));
        d.gross.push_back(gross * cut);
        if (t + 1 == rows) {
            d.risk = risk;
            for (size_t j = 0; j < N; ++j) {
                d.weights.push_back(std::clamp(w[j] * k, major[j] ? -lim.maxWeight : -shorts, lim.maxWeight) * cut);
                d.vol.push_back(side[j].live[t] ? side[j].vol[t] : kNaN);
                d.forecast.push_back(can[j] ? mu[j] : kNaN);
                d.forecasts += can[j];
            }
        }
        for (size_t j = 0; j < N; ++j) {
            if (w[j] == 0) continue;
            own.now += w[j] * side[j].net[t];
            own.on = true;
            w[j] *= 1 + side[j].move[t];
        }
    }
    return d;
}

}  // namespace cw::learned
