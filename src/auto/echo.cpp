#include "auto/echo.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <numeric>

#include "core/util.hpp"

namespace cw::echo {

namespace {

// pandas Series.rolling(window, min_periods).std() (ddof 1), NaN values skipped.
std::vector<double> rollingStd(const std::vector<double>& x, int window, int minPeriods) {
    const size_t n = x.size();
    std::vector<double> out(n, kNaN);
    std::vector<double> v;
    v.reserve(static_cast<size_t>(window));
    for (size_t t = 0; t < n; ++t) {
        v.clear();
        const size_t from = t + 1 >= static_cast<size_t>(window) ? t + 1 - static_cast<size_t>(window) : 0;
        for (size_t i = from; i <= t; ++i)
            if (!std::isnan(x[i])) v.push_back(x[i]);
        if (v.size() < static_cast<size_t>(std::max(minPeriods, 1)) || v.size() < 2) continue;
        bool same = true;
        for (double a : v) same = same && a == v[0];
        if (same) {
            out[t] = 0.0;  // pandas gives exactly 0 for a window of equal values
            continue;
        }
        double mean = 0;
        for (double a : v) mean += a;
        mean /= static_cast<double>(v.size());
        double ss = 0;
        for (double a : v) ss += (a - mean) * (a - mean);
        out[t] = std::sqrt(ss / static_cast<double>(v.size() - 1));
    }
    return out;
}

// pandas Series.rolling(window, min_periods).median(), NaN values skipped.
std::vector<double> rollingMedian(const std::vector<double>& x, int window, int minPeriods) {
    const size_t n = x.size();
    std::vector<double> out(n, kNaN);
    std::vector<double> v;
    for (size_t t = 0; t < n; ++t) {
        v.clear();
        const size_t from = t + 1 >= static_cast<size_t>(window) ? t + 1 - static_cast<size_t>(window) : 0;
        for (size_t i = from; i <= t; ++i)
            if (!std::isnan(x[i])) v.push_back(x[i]);
        if (v.empty() || v.size() < static_cast<size_t>(minPeriods)) continue;
        std::sort(v.begin(), v.end());
        const size_t m = v.size() / 2;
        out[t] = v.size() % 2 ? v[m] : (v[m - 1] + v[m]) / 2.0;
    }
    return out;
}

std::string dateText(double t) {
    std::time_t s = static_cast<std::time_t>(t);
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

Panel makePanel(const std::map<std::string, std::vector<Candle>>& bars) {
    Panel p;
    std::vector<double> days;
    for (const auto& [coin, cs] : bars)
        for (const auto& c : cs) days.push_back(c.t);
    std::sort(days.begin(), days.end());
    days.erase(std::unique(days.begin(), days.end()), days.end());
    p.days = days;
    for (const auto& [coin, cs] : bars) {
        std::vector<double> close(days.size(), kNaN), qvol(days.size(), kNaN);
        for (const auto& c : cs) {
            const size_t i = static_cast<size_t>(std::lower_bound(days.begin(), days.end(), c.t) - days.begin());
            close[i] = c.c;
            qvol[i] = c.turnover;
        }
        p.coins.push_back(coin);
        p.close.push_back(std::move(close));
        p.qvol.push_back(std::move(qvol));
    }
    return p;
}

namespace {

using Grid = std::vector<std::vector<double>>;  // [day][coin in play]

// What both books are built from, for the coins in play.
struct Inputs {
    size_t T = 0, N = 0;
    std::vector<size_t> cols;                    // their columns in the panel
    std::vector<std::vector<double>> ret, sig, inv;  // [coin][day]: day's return, trend strength, inverse volatility
    std::vector<std::vector<char>> elig;         // [coin][day]: tradable
};

Inputs makeInputs(const Panel& p, const Params& prm, const std::set<std::string>& exclude) {
    Inputs in;
    const size_t T = in.T = p.rows();
    for (size_t c = 0; c < p.coins.size(); ++c)
        if (!exclude.count(p.coins[c])) in.cols.push_back(c);  // the coins in play, in panel order
    const size_t N = in.N = in.cols.size();
    in.ret.resize(N), in.sig.resize(N), in.inv.resize(N), in.elig.resize(N);
    for (size_t j = 0; j < N; ++j) {
        const auto& close = p.close[in.cols[j]];
        const auto& qvol = p.qvol[in.cols[j]];
        auto& r = in.ret[j];
        r.assign(T, kNaN);
        for (size_t t = 1; t < T; ++t)
            if (!std::isnan(close[t]) && !std::isnan(close[t - 1])) r[t] = close[t] / close[t - 1] - 1.0;
        // Eligibility: a bar today, minHistory bars in a row, enough volume.
        const auto liq = rollingMedian(qvol, prm.liqLookback, prm.liqLookback / 2);
        auto& e = in.elig[j];
        e.assign(T, 0);
        for (size_t t = 0; t < T; ++t) {
            // has.rolling(minHistory, min_periods=minHistory).sum() >= minHistory
            int cnt = 0;
            if (t + 1 >= static_cast<size_t>(prm.minHistory))
                for (size_t i = t + 1 - static_cast<size_t>(prm.minHistory); i <= t; ++i) cnt += !std::isnan(close[i]);
            const bool hist = t + 1 >= static_cast<size_t>(prm.minHistory) && cnt >= prm.minHistory;
            e[t] = !std::isnan(close[t]) && hist && liq[t] >= prm.minDollarVol;
        }
        const auto vol = rollingStd(r, prm.strengthVol, prm.strengthVol / 2);
        auto& sig = in.sig[j];
        sig.assign(T, 0.0);
        for (int L : prm.lookbacks) {
            const double sq = std::sqrt(static_cast<double>(L));
            for (size_t t = 0; t < T; ++t) {
                double pct = kNaN;
                if (t >= static_cast<size_t>(L) && !std::isnan(close[t]) && !std::isnan(close[t - static_cast<size_t>(L)]))
                    pct = close[t] / close[t - static_cast<size_t>(L)] - 1.0;
                sig[t] += std::tanh(prm.k * pct / (vol[t] * sq));
            }
        }
        for (auto& s : sig) s /= static_cast<double>(prm.lookbacks.size());
        auto& inv = in.inv[j];
        inv.assign(T, 0.0);
        for (int L : prm.invVolWindows) {
            const auto sd = rollingStd(r, L, L / 2);
            // A volatility of (almost) zero: the price stopped moving (halted or being delisted).
            for (size_t t = 0; t < T; ++t) inv[t] += sd[t] > 1e-6 ? 1.0 / sd[t] : kNaN;
        }
        for (auto& v : inv) v /= static_cast<double>(prm.invVolWindows.size());
    }
    return in;
}

// Gross 1 each day (NaN counts as nothing), then the average of the EMAs.
Grid smoothed(const Grid& raw, const std::vector<int>& spans, size_t N) {
    const size_t T = raw.size();
    Grid w(T, std::vector<double>(N, 0.0)), ew = w;
    for (size_t t = 0; t < T; ++t) {
        double s = 0;
        for (double v : raw[t])
            if (!std::isnan(v)) s += std::fabs(v);
        if (s == 0) continue;
        for (size_t j = 0; j < N; ++j) w[t][j] = std::isnan(raw[t][j]) ? 0.0 : raw[t][j] / s;
    }
    for (int span : spans) {
        const double decay = 1.0 - 2.0 / (static_cast<double>(span) + 1.0);
        for (size_t j = 0; j < N; ++j) {
            double num = 0, den = 0;
            for (size_t t = 0; t < T; ++t) {
                num = w[t][j] + decay * num;
                den = 1.0 + decay * den;
                ew[t][j] += num / den;
            }
        }
    }
    for (auto& row : ew)
        for (auto& v : row) v /= static_cast<double>(spans.size());
    return ew;
}

// Echo's book before the volatility target: strength x inverse volatility, smoothed, the topN largest.
Grid trendBook(const Inputs& in, const Params& prm) {
    const size_t T = in.T, N = in.N;
    Grid raw(T, std::vector<double>(N, 0.0));
    for (size_t j = 0; j < N; ++j)
        for (size_t t = 0; t < T; ++t) raw[t][j] = in.elig[j][t] ? in.sig[j][t] * in.inv[j][t] : 0.0;
    Grid ew = smoothed(raw, prm.spans, N);
    // The topN largest, rescaled back to the gross before the cut.
    std::vector<size_t> order(N);
    for (size_t t = 0; t < T && prm.topN > 0; ++t) {
        auto& row = ew[t];
        std::iota(order.begin(), order.end(), size_t{0});
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return std::fabs(row[a]) > std::fabs(row[b]); });
        double before = 0, kept = 0;
        for (double v : row) before += std::fabs(v);
        std::vector<double> out(N, 0.0);
        for (size_t r = 0; r < order.size() && r < static_cast<size_t>(prm.topN); ++r) {
            out[order[r]] = row[order[r]];
            kept += std::fabs(row[order[r]]);
        }
        if (kept == 0) {
            std::fill(row.begin(), row.end(), 0.0);
            continue;
        }
        const double f = before / kept;
        for (size_t j = 0; j < N; ++j) row[j] = out[j] * f;
    }
    return ew;
}

// pandas Series.ewm(span, min_periods).mean(): days without a value only age the average.
std::vector<double> ewmMean(const std::vector<double>& x, int span, int minPeriods) {
    std::vector<double> out(x.size(), kNaN);
    const double decay = 1.0 - 2.0 / (static_cast<double>(span) + 1.0);
    double mean = kNaN, weight = 1.0;
    int seen = 0;
    for (size_t t = 0; t < x.size(); ++t) {
        const bool has = !std::isnan(x[t]);
        seen += has;
        if (std::isnan(mean)) {
            if (has) mean = x[t];
        } else {
            weight *= decay;
            if (has) {
                mean = (weight * mean + x[t]) / (weight + 1.0);
                weight += 1.0;
            }
        }
        if (seen >= minPeriods) out[t] = mean;
    }
    return out;
}

// The order-flow book before the volatility target: coins ranked by the averages of their
// market-buy share, long the top and short the bottom, by inverse volatility, smoothed.
// `reading` receives the last day's 20-day average (the middle window), `ranked` its coin count.
Grid flowBook(const Panel& p, const Inputs& in, const Params& prm, std::vector<double>& reading, int& ranked) {
    const FlowParams& f = prm.flow;
    const size_t T = in.T, N = in.N, lag = static_cast<size_t>(std::max(0, p.shareLag));
    std::vector<std::vector<std::vector<double>>> avg(f.windows.size(), std::vector<std::vector<double>>(N));
    for (size_t j = 0; j < N; ++j)
        for (size_t w = 0; w < f.windows.size(); ++w) {
            auto e = ewmMean(p.share[in.cols[j]], f.windows[w], std::max(5, f.windows[w] / 2));
            // Known only `lag` days later.
            std::vector<double> late(T, kNaN);
            for (size_t t = lag; t < T; ++t) late[t] = e[t - lag];
            avg[w][j] = std::move(late);
        }
    reading.assign(N, kNaN);
    if (T > 0)
        for (size_t j = 0; j < N; ++j) reading[j] = avg[f.windows.size() / 2][j][T - 1];
    ranked = 0;
    Grid raw(T, std::vector<double>(N, 0.0));
    std::vector<size_t> idx;
    std::vector<double> mix(N);
    for (size_t t = 0; t < T; ++t) {
        std::fill(mix.begin(), mix.end(), 0.0);
        auto usable = [&](size_t j) { return in.elig[j][t] && in.inv[j][t] > 0 && !std::isnan(in.sig[j][t]); };
        for (size_t w = 0; w < f.windows.size(); ++w) {
            idx.clear();
            for (size_t j = 0; j < N; ++j)
                if (usable(j) && !std::isnan(avg[w][j][t])) idx.push_back(j);
            std::vector<double> rank(N, kNaN);
            if (static_cast<int>(idx.size()) >= f.minCoins) {
                std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return avg[w][a][t] < avg[w][b][t]; });
                for (size_t i = 0; i < idx.size(); ++i) rank[idx[i]] = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(idx.size() - 1);
            }
            for (size_t j = 0; j < N; ++j) mix[j] += rank[j] / static_cast<double>(f.windows.size());
        }
        idx.clear();
        for (size_t j = 0; j < N; ++j)
            if (!std::isnan(mix[j])) {
                mix[j] = std::round(mix[j] * 1e9) / 1e9;  // equal sums of ranks are ties
                idx.push_back(j);
            }
        const int n = static_cast<int>(idx.size());
        if (t + 1 == T) ranked = n;
        if (n < f.minCoins) continue;
        std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return mix[a] < mix[b]; });
        const size_t k = static_cast<size_t>(std::max(1, std::min(std::max(f.minSide, static_cast<int>(f.side * n)), n / 2)));
        double up = 0, down = 0;
        for (size_t i = 0; i < k; ++i) down += in.inv[idx[i]][t], up += in.inv[idx[idx.size() - 1 - i]][t];
        for (size_t i = 0; i < k; ++i) {
            raw[t][idx[i]] = -0.5 * in.inv[idx[i]][t] / down;
            const size_t u = idx[idx.size() - 1 - i];
            raw[t][u] = 0.5 * in.inv[u][t] / up;
        }
    }
    return smoothed(raw, prm.spans, N);
}

// A book's own daily return (held from close t over t+1, costBps a side on what it trades).
std::vector<double> ownReturns(const Grid& w, const Inputs& in, double costBps) {
    const size_t T = in.T, N = in.N;
    std::vector<double> net(T, 0.0);
    double turned = 0;
    for (size_t t = 0; t < T; ++t) {
        double gross = 0;
        if (t > 0)
            for (size_t j = 0; j < N; ++j) {
                const double R = std::isnan(in.ret[j][t]) ? 0.0 : in.ret[j][t];
                gross += w[t - 1][j] * R;
            }
        double tn = 0;
        for (size_t j = 0; j < N; ++j) {
            const double R = std::isnan(in.ret[j][t]) ? 0.0 : in.ret[j][t];
            const double wp = t > 0 ? w[t - 1][j] : 0.0;
            const double drift = wp * (1.0 + R) / (1.0 + gross);
            tn += std::fabs(w[t][j] - drift);
        }
        net[t] = gross - (t > 0 ? turned * costBps / 1e4 : 0.0);
        turned = tn;
    }
    return net;
}

// The factors that bring a book to the target volatility: its own trailing one, a day late.
std::vector<double> volScale(const std::vector<double>& net, const Params& prm, double maxScale) {
    const auto rv = rollingStd(net, prm.volLookback, prm.volLookback / 2);
    std::vector<double> scale(net.size(), 0.0);
    for (size_t t = 1; t < net.size(); ++t) {
        const double v = rv[t - 1] * std::sqrt(365.0);
        scale[t] = std::isnan(v) ? 0.0 : std::min(prm.targetVol / v, maxScale);
    }
    return scale;
}

// Scales a book to a steady volatility of 1 a year on its own last riskDays, a day late.
std::vector<double> unitScale(const std::vector<double>& net, const FlowParams& f) {
    std::vector<double> scale(net.size(), 0.0);
    const auto sd = rollingStd(net, f.riskDays, f.minRiskDays + 1);
    for (size_t t = 1; t < net.size(); ++t) {
        const double v = sd[t - 1] * std::sqrt(365.0);
        if (v > 0) scale[t] = std::min(1.0 / v, f.maxUnit);
    }
    return scale;
}

}  // namespace

void addShares(Panel& p, const std::map<std::string, std::vector<flow::Day>>& days) {
    const size_t T = p.rows();
    p.share.assign(p.coins.size(), std::vector<double>(T, kNaN));
    p.shareLag = 0;
    if (T == 0) return;
    std::vector<size_t> last;  // the newest row with a share, per coin that has any
    for (size_t c = 0; c < p.coins.size(); ++c) {
        auto it = days.find(p.coins[c]);
        if (it == days.end()) continue;
        size_t newest = 0;
        bool any = false;
        for (const auto& d : it->second) {
            const size_t i = static_cast<size_t>(std::lower_bound(p.days.begin(), p.days.end(), d.t - 1.0) - p.days.begin());
            if (i >= T || std::fabs(p.days[i] - d.t) > 1.0) continue;
            p.share[c][i] = d.share;
            newest = i;
            any = true;
        }
        if (any) last.push_back(newest);
    }
    if (last.empty()) {
        p.share.clear();
        return;
    }
    std::sort(last.begin(), last.end());
    p.shareLag = static_cast<int>(T - 1 - last[last.size() / 5]);
}

bool tradableLately(const std::vector<Candle>& bars, const Params& prm, int days) {
    std::vector<double> q;
    for (const auto& c : bars) q.push_back(c.turnover);
    const auto liq = rollingMedian(q, prm.liqLookback, prm.liqLookback / 2);
    for (size_t i = liq.size(); i-- > 0 && days-- > 0;)
        if (liq[i] >= prm.minDollarVol) return true;
    return false;
}

Book targetWeights(const Panel& p, const Params& prm, const std::set<std::string>& exclude,
                   std::vector<std::vector<double>>* all) {
    const size_t T = p.rows();
    Book book;
    book.weights.assign(p.coins.size(), 0.0);
    book.eligible.assign(p.coins.size(), false);
    if (all) all->assign(T, std::vector<double>(p.coins.size(), 0.0));
    if (T == 0) return book;
    const Inputs in = makeInputs(p, prm, exclude);
    const size_t N = in.N;
    Grid w = trendBook(in, prm);

    // Order flow beside it: both books at the same risk, added up.
    const FlowParams& f = prm.flow;
    std::vector<double> trendPart(N, 0.0), flowPart(N, 0.0), reading;
    if (f.on && p.share.size() == p.coins.size() && p.shareLag <= f.maxLag) {
        int ranked = 0;
        const Grid fw = flowBook(p, in, prm, reading, ranked);
        if (ranked >= f.minCoins) {
            const auto ku = unitScale(ownReturns(w, in, prm.costBps), f), kf = unitScale(ownReturns(fw, in, prm.costBps), f);
            for (size_t t = 0; t < T; ++t)
                for (size_t j = 0; j < N; ++j) {
                    if (t + 1 == T) trendPart[j] = w[t][j] * ku[t], flowPart[j] = fw[t][j] * kf[t];
                    w[t][j] = w[t][j] * ku[t] + fw[t][j] * kf[t];
                }
            book.flowUsed = true;
            book.flowCoins = ranked;
        }
    }

    // The volatility target and the gross limit on the whole account.
    const std::vector<double> scale = volScale(ownReturns(w, in, prm.costBps), prm, book.flowUsed ? 1e9 : prm.maxScale);
    std::vector<double> factor(T, 0.0);
    for (size_t t = 0; t < T; ++t) {
        double g = 0;
        for (size_t j = 0; j < N; ++j) {
            w[t][j] *= scale[t];
            g += std::fabs(w[t][j]);
        }
        const double cut = g > 0 ? std::min(prm.maxGross / g, 1.0) : 1.0;
        for (auto& v : w[t]) v *= cut;
        factor[t] = scale[t] * cut;
        if (book.flowUsed) {
            // Coins without a bar today and positions too small to matter are not held; the rest
            // takes over their size.
            double before = 0, kept = 0;
            for (size_t j = 0; j < N; ++j) {
                if (std::isnan(p.close[in.cols[j]][t])) w[t][j] = 0;
                before += std::fabs(w[t][j]);
                if (std::fabs(w[t][j]) < f.drop) w[t][j] = 0;
                kept += std::fabs(w[t][j]);
            }
            if (kept > 0) {
                for (auto& v : w[t]) v *= before / kept;
                factor[t] *= before / kept;
            }
        }
        if (all)
            for (size_t j = 0; j < N; ++j) (*all)[t][in.cols[j]] = w[t][j];
    }
    for (size_t j = 0; j < N; ++j) {
        book.weights[in.cols[j]] = w[T - 1][j];
        book.eligible[in.cols[j]] = in.elig[j][T - 1] != 0;
        book.eligibleCount += in.elig[j][T - 1] != 0;
    }
    book.scale = scale[T - 1];
    if (book.flowUsed) {
        book.trendPart.assign(p.coins.size(), 0.0);
        book.flowPart.assign(p.coins.size(), 0.0);
        book.reading.assign(p.coins.size(), kNaN);
        for (size_t j = 0; j < N; ++j) {
            if (w[T - 1][j] != 0) {
                book.trendPart[in.cols[j]] = trendPart[j] * factor[T - 1];
                book.flowPart[in.cols[j]] = flowPart[j] * factor[T - 1];
            }
            book.reading[in.cols[j]] = reading[j];
        }
    }
    return book;
}

bool excludedName(const std::string& base) {
    static const std::set<std::string> kNames = {"NVDA", "TSLA", "MSTR", "SPY", "QQQ", "INTC", "MU", "MRVL", "AMD", "SNDK",
                                                 "SKHYNIX", "NOK", "EWY", "SOXL", "CRCL", "SPCX", "XAG", "XAU", "XAUT", "PAXG",
                                                 "CL", "BZ", "SLX", "BILL", "COIN", "GENIUS", "CHIP", "BTW", "ZEST"};
    return kNames.count(base) > 0;
}

bool inUniverse(const Instrument& ins) {
    if (ins.quote != "USDT" || ins.status != "Trading" || ins.base.empty()) return false;
    if (!ins.contractType.empty() && ins.contractType != "LinearPerpetual") return false;
    if (!ins.isCrypto() || excludedName(ins.base)) return false;
    return true;
}

double minTradeUsdt(const Instrument& ins, double price) {
    return std::max({ins.minNotional, ins.minOrderQty * price, ins.qtyStep * price});
}

Targets computeTargets(const Panel& p, const std::map<std::string, std::string>& symbols, const Params& prm,
                       const std::set<std::string>& skip, double leverage) {
    Targets out;
    out.universe = static_cast<int>(p.coins.size());
    if (p.coins.size() < 5 || p.rows() < static_cast<size_t>(prm.minHistory)) {
        out.error = "not enough daily bars (" + std::to_string(p.coins.size()) + " markets, " + std::to_string(p.rows()) + " days)";
        return out;
    }
    for (const auto& c : p.coins)
        if (skip.count(c)) out.skipped.push_back(c);
    const Book book = targetWeights(p, prm, skip);
    const size_t last = p.rows() - 1;
    std::map<std::string, double> w;
    for (size_t j = 0; j < p.coins.size(); ++j) {
        if (std::isnan(p.close[j][last])) continue;  // its data stopped before the last close (delisted or halted)
        const double v = book.weights[j];
        if (std::fabs(v) > 1e-6) w[p.coins[j]] = v * leverage;
    }
    double gross = 0;
    for (const auto& [c, v] : w) gross += std::fabs(v);
    if (gross > prm.maxGross) {
        for (auto& [c, v] : w) v *= prm.maxGross / gross;
        gross = prm.maxGross;
    }
    if (book.flowUsed) {
        out.flowUsed = true;
        out.flowCoins = book.flowCoins;
        out.flowAsof = dateText(p.days[last - static_cast<size_t>(p.shareLag)]);
    } else if (prm.flow.on) {
        out.flowNote = p.share.empty() ? std::string("no market-buy volumes from Binance yet")
                       : p.shareLag > prm.flow.maxLag
                           ? "the newest market-buy volumes are " + std::to_string(p.shareLag) + " days old"
                           : "fewer than " + std::to_string(prm.flow.minCoins) + " tradable coins have market-buy volumes";
    }
    for (const auto& [c, v] : w) {
        auto it = symbols.find(c);
        if (it == symbols.end()) continue;
        if (book.flowUsed) {
            const size_t j = static_cast<size_t>(std::find(p.coins.begin(), p.coins.end(), c) - p.coins.begin());
            const double f = book.weights[j] != 0 ? v / book.weights[j] : 0.0;
            out.why[it->second] = {book.trendPart[j] * f, book.flowPart[j] * f, book.reading[j]};
        }
        out.weights[it->second] = v;
        out.net += v;
        out.longs += v > 0;
        out.shorts += v < 0;
    }
    out.gross = gross;
    out.eligible = book.eligibleCount;
    out.scale = book.scale;
    out.asofTime = p.days.back();
    out.asof = dateText(p.days.back());
    return out;
}

std::string whyText(const Targets::Why& w) {
    const double total = std::fabs(w.trend) + std::fabs(w.flow);
    if (!(total > 0)) return "";
    std::string what = std::fabs(w.flow) < 0.15 * total    ? "its trend"
                       : std::fabs(w.trend) < 0.15 * total ? "order flow"
                       : (w.trend > 0) == (w.flow > 0)     ? "its trend and order flow"
                       : std::fabs(w.trend) > std::fabs(w.flow) ? "its trend, against order flow"
                                                                : "order flow, against its trend";
    if (!std::isnan(w.share))
        what += std::string(" (") + (w.share >= 0 ? "buyers" : "sellers") + " lead by " + fmt(std::fabs(w.share) * 100, 1) + "% of its volume)";
    return what;
}

std::vector<PlannedOrder> reconcile(const std::map<std::string, double>& weights, double equity,
                                    const std::map<std::string, double>& positions,
                                    const std::map<std::string, double>& prices,
                                    const std::map<std::string, Instrument>& instruments, double minOrder, double band) {
    std::set<std::string> symbols;
    for (const auto& [s, v] : weights) symbols.insert(s);
    for (const auto& [s, v] : positions) symbols.insert(s);
    std::vector<PlannedOrder> out;
    for (const auto& sym : symbols) {
        auto pit = prices.find(sym);
        const double price = pit == prices.end() ? 0.0 : pit->second;
        if (!(price > 0)) continue;
        auto wit = weights.find(sym);
        const double w = wit == weights.end() ? 0.0 : wit->second;
        auto cit = positions.find(sym);
        const double cur = cit == positions.end() ? 0.0 : cit->second;
        const double tgtNotional = w * equity;
        const double tgtQty = tgtNotional / price;
        const double deltaQty = tgtQty - cur;
        const double deltaNotional = deltaQty * price;
        if (std::fabs(deltaQty) <= 0) continue;
        const bool isClose = w == 0.0 && cur != 0.0;
        const bool isNew = cur == 0.0;
        auto iit = instruments.find(sym);
        const double symMin = iit == instruments.end() ? 0.0 : iit->second.minNotional;
        const double step = iit == instruments.end() ? 0.0 : iit->second.qtyStep;
        const double minQty = iit == instruments.end() ? 0.0 : iit->second.minOrderQty;
        const double floor = std::max(minOrder, symMin);
        if (!isClose && !isNew) {
            if (std::fabs(deltaNotional) < std::max(floor, band * std::fabs(tgtNotional))) continue;
        } else if (std::fabs(deltaNotional) < floor && !isClose) {
            continue;
        }
        auto roundQty = [&](double q) { return step > 0 ? floorToStep(std::fabs(q), step) : std::fabs(q); };
        double qty = roundQty(deltaQty);
        if (qty <= 0) {
            if (!isClose) continue;
            qty = roundQty(cur);  // still try to close a small leftover
            if (qty <= 0) continue;
        }
        const bool shrink = cur != 0 && (cur > 0) == (tgtQty > 0) && std::fabs(tgtQty) < std::fabs(cur);
        // Rounding down can leave less than the exchange takes; it would refuse the order.
        if (!isClose && (qty < minQty || (!shrink && qty * price < symMin))) continue;
        PlannedOrder o;
        o.symbol = sym;
        o.buy = deltaQty > 0;
        o.qty = qty;
        o.reduceOnly = isClose || shrink;
        o.notional = qty * price;
        o.reason = isNew ? "open" : isClose ? "close" : o.reduceOnly ? "trim" : "adjust";
        out.push_back(std::move(o));
    }
    return out;
}

}  // namespace cw::echo
