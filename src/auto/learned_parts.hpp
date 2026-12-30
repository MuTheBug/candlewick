// What the files of the learned engine share.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "auto/learned.hpp"
#include "auto/series.hpp"

namespace cw::learned {

// The readings in the order the models were fitted on (strategy/relearn.py, second.py, rounds/w4.py, rounds/z7.py, rounds/z9.py).
extern const std::array<const char*, kReadings> kNames;

namespace parts {

using series::ok;
using series::Vec;

// Binance's turnover is what the models know. Bybit's is about this share of it (strategy/bybit_search.py).
inline constexpr double kShare = 0.35;

// The hours of a market by day.
struct Clock {
    long first;
    explicit Clock(const Market& m) : first(m.first()) {}
    size_t day(size_t i) const { return i / 24; }  // the first hour is one from 00:00 UTC
};
inline bool in(const std::vector<char>& member, size_t day) { return day < member.size() && member[day]; }

// Closes, with gaps of up to `gap` hours filled.
inline Vec closes(const Coin& k, int gap) {
    Vec c(k.close.size(), kNaN);
    double last = kNaN;
    int since = 0;
    for (size_t i = 0; i < c.size(); ++i) {
        if (const double x = k.close[i]; ok(x)) {
            last = x;
            since = 0;
        } else {
            ++since;
        }
        if (since <= gap) c[i] = last;
    }
    return c;
}

// A coin's hours: closes, their logs, returns and hourly volatility.
struct Track {
    size_t n;
    Vec c, lc, r, v;
    Vec z, sum;  // the returns, 0 where there is none, and their running sum
    explicit Track(const Coin& k) : n(k.close.size()), c(closes(k, 6)), lc(n), r(n, kNaN), z(n, 0.0), sum(n + 1, 0.0) {
        Vec sq(n, kNaN);
        for (size_t i = 0; i < n; ++i) {
            lc[i] = std::log(c[i]);
            if (i > 0) r[i] = lc[i] - lc[i - 1];
            if (ok(r[i])) {
                z[i] = r[i];
                const double x = std::clamp(r[i], -0.2, 0.2);
                sq[i] = x * x;
            }
            sum[i + 1] = sum[i] + z[i];
        }
        v = series::ewmMean(sq, series::alphaOfHalflife(240), 72);
        for (double& x : v) x = ok(x) ? std::max(std::sqrt(x), 1e-3) : kNaN;
    }
    double total(size_t i, size_t k) const { return i + 1 >= k ? sum[i + 1] - sum[i + 1 - k] : kNaN; }
};

// Sums of products of the coins' moves, and how much they weigh, fading.
class Pairs {
public:
    Pairs(size_t coins, double halflife) : n_(coins), keep_(std::pow(0.5, 1 / halflife)), s_(coins * (coins + 1) / 2, 0.0), w_(s_.size(), 0.0) {}
    void add(const double* z, const double* live);  // one more bar: each coin's move in usual sizes (0 where there is none), and 1 where there is one
    double sum(size_t i, size_t j) const { return i >= j ? s_[i * (i + 1) / 2 + j] : s_[j * (j + 1) / 2 + i]; }
    double weight(size_t i, size_t j) const { return i >= j ? w_[i * (i + 1) / 2 + j] : w_[j * (j + 1) / 2 + i]; }

private:
    size_t n_;
    double keep_;
    Vec s_, w_;  // the lower triangle, row by row
};
// Correlations between the coins of `act`, 40% of the way towards one common movement. Column by column.
Vec correlations(const Pairs& p, const std::vector<size_t>& act);

// Correlations estimated pair by pair need not fit together: made to (no eigenvalue under the floor, ones on the diagonal).
class Mended {
public:
    Mended(Vec c, size_t n, double floor);
    Vec inverseDiagonal() const;
    Vec inverseTimes(const Vec& x) const;
    static Vec matrix(Vec c, size_t n, double floor);  // the mended correlations themselves

private:
    size_t n_;
    Vec v_;        // the inverse of the Cholesky factor, row by row, when there is nothing to mend; else the eigenvectors, column by column,
    Vec d_, size_; // the eigenvalues, and the roots of the diagonal before it is ones again
    bool sound_;   // nothing to mend
};

// Work shared out between a few threads; stops early when cancelled.
inline void together(size_t jobs, const std::function<void(size_t)>& job, const std::atomic<bool>* cancel = nullptr) {
    std::atomic<size_t> next{0};
    const auto work = [&] {
        for (size_t j; (j = next++) < jobs && !(cancel && cancel->load());) job(j);
    };
    std::vector<std::thread> pool;
    for (size_t t = 1; t < std::min<size_t>(std::min<size_t>(4, jobs), std::max(1u, std::thread::hardware_concurrency())); ++t) pool.emplace_back(work);
    work();
    for (auto& t : pool) t.join();
}

// ---- The readings (learned_readings.cpp).

// What the coins looked at do together, hour by hour.
struct Tide {
    size_t n;
    Vec m, sum, sq2;               // the mean of their returns; running sums of it and of its squares
    Vec vol, herd, fast, rising;
    Vec fade, fadeUp, fadeDown;    // fading sums of squares (half-life 30 days): all hours, those that rose, those that fell
    Vec last, last4, fadeLast, fadeLast4;  // the market's hour before and four hours before, and the same of their squares
    Vec turnover;                  // running sum of all turnover
    Vec interest;                  // log of all open interest in USDT
    Vec coins;                     // how many there are
    Vec btc, btc2, btcVol, eth;    // Bitcoin's returns and their squares, running sums; its volatility; Ether's returns, running sum
    explicit Tide(const Market& m);
    static double over(const Vec& s, size_t i, size_t k) { return i + 1 >= k ? s[i + 1] - s[i + 1 - k] : kNaN; }
};

// The readings of some hours in a row: of each hour the coins looked at, by their place in the market, and their rows.
struct Table {
    struct Hour {
        std::vector<size_t> coin;
        std::vector<const float*> row;
    };
    size_t from = 0;                        // the first hour
    std::vector<Hour> hours;
    std::vector<std::vector<float>> seen;   // the rows, coin by coin
};
// With Market::barOpen() and the last hour the one before it is needed too.
Table readings(const Market& m, const Tide& tide, size_t from, size_t to, const std::atomic<bool>* cancel = nullptr);

bool fits(const Market& m);  // its columns have the lengths they should, and Bitcoin and Ether are there

}  // namespace parts
}  // namespace cw::learned
