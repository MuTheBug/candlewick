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

Book targetWeights(const Panel& p, const Params& prm, const std::set<std::string>& exclude,
                   std::vector<std::vector<double>>* all) {
    const size_t T = p.rows();
    std::vector<size_t> cols;  // the coins in play, in panel order
    for (size_t c = 0; c < p.coins.size(); ++c)
        if (!exclude.count(p.coins[c])) cols.push_back(c);
    const size_t N = cols.size();
    Book book;
    book.weights.assign(p.coins.size(), 0.0);
    book.eligible.assign(p.coins.size(), false);
    if (all) all->assign(T, std::vector<double>(p.coins.size(), 0.0));
    if (T == 0) return book;

    // raw[t][j]: strength x inverse vol where eligible (0 where not, NaN where unknown).
    std::vector<std::vector<double>> raw(T, std::vector<double>(N, 0.0));
    std::vector<std::vector<double>> ret(N);
    std::vector<std::vector<char>> elig(N);
    for (size_t j = 0; j < N; ++j) {
        const auto& close = p.close[cols[j]];
        const auto& qvol = p.qvol[cols[j]];
        auto& r = ret[j];
        r.assign(T, kNaN);
        for (size_t t = 1; t < T; ++t)
            if (!std::isnan(close[t]) && !std::isnan(close[t - 1])) r[t] = close[t] / close[t - 1] - 1.0;
        // Eligibility: a bar today, minHistory bars in a row, enough volume.
        const auto liq = rollingMedian(qvol, prm.liqLookback, prm.liqLookback / 2);
        auto& e = elig[j];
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
        std::vector<double> sig(T, 0.0);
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
        std::vector<double> inv(T, 0.0);
        for (int L : prm.invVolWindows) {
            const auto sd = rollingStd(r, L, L / 2);
            // A volatility of (almost) zero: the price stopped moving (halted or being delisted).
            for (size_t t = 0; t < T; ++t) inv[t] += sd[t] > 1e-6 ? 1.0 / sd[t] : kNaN;
        }
        for (auto& v : inv) v /= static_cast<double>(prm.invVolWindows.size());
        for (size_t t = 0; t < T; ++t) raw[t][j] = e[t] ? sig[t] * inv[t] : 0.0;
    }

    // Gross 1 each day, then the EMAs.
    std::vector<std::vector<double>> w(T, std::vector<double>(N, 0.0));
    for (size_t t = 0; t < T; ++t) {
        double s = 0;
        for (double v : raw[t])
            if (!std::isnan(v)) s += std::fabs(v);
        if (s == 0) continue;
        for (size_t j = 0; j < N; ++j) w[t][j] = std::isnan(raw[t][j]) ? 0.0 : raw[t][j] / s;
    }
    std::vector<std::vector<double>> ew(T, std::vector<double>(N, 0.0));
    for (int span : prm.spans) {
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
        for (auto& v : row) v /= static_cast<double>(prm.spans.size());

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

    // The book's own daily return (held from close t over t+1, 7 bps a side), its
    // trailing volatility, and the scale that brings it to the target.
    std::vector<double> net(T, 0.0), turn(T, 0.0);
    for (size_t t = 0; t < T; ++t) {
        double gross = 0;
        if (t > 0)
            for (size_t j = 0; j < N; ++j) {
                const double R = std::isnan(ret[j][t]) ? 0.0 : ret[j][t];
                gross += ew[t - 1][j] * R;
            }
        double tn = 0;
        for (size_t j = 0; j < N; ++j) {
            const double R = std::isnan(ret[j][t]) ? 0.0 : ret[j][t];
            const double wp = t > 0 ? ew[t - 1][j] : 0.0;
            const double drift = wp * (1.0 + R) / (1.0 + gross);
            tn += std::fabs(ew[t][j] - drift);
        }
        turn[t] = tn;
        const double cost = t > 0 ? turn[t - 1] * prm.costBps / 1e4 : 0.0;
        net[t] = gross - cost;
    }
    const auto rv = rollingStd(net, prm.volLookback, prm.volLookback / 2);
    std::vector<double> scale(T, 0.0);
    for (size_t t = 1; t < T; ++t) {
        const double v = rv[t - 1] * std::sqrt(365.0);
        scale[t] = std::isnan(v) ? 0.0 : std::min(prm.targetVol / v, prm.maxScale);
    }
    for (size_t t = 0; t < T; ++t) {
        double g = 0;
        for (size_t j = 0; j < N; ++j) {
            ew[t][j] *= scale[t];
            g += std::fabs(ew[t][j]);
        }
        if (g > 0) {
            const double f = std::min(prm.maxGross / g, 1.0);
            for (auto& v : ew[t]) v *= f;
        }
        if (all)
            for (size_t j = 0; j < N; ++j) (*all)[t][cols[j]] = ew[t][j];
    }
    for (size_t j = 0; j < N; ++j) {
        book.weights[cols[j]] = ew[T - 1][j];
        book.eligible[cols[j]] = elig[j][T - 1] != 0;
        book.eligibleCount += elig[j][T - 1] != 0;
    }
    book.scale = scale[T - 1];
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
    for (const auto& [c, v] : w) {
        auto it = symbols.find(c);
        if (it == symbols.end()) continue;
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
        if (qty < minQty && !isClose) continue;  // the exchange would refuse it
        const bool shrink = cur != 0 && (cur > 0) == (tgtQty > 0) && std::fabs(tgtQty) < std::fabs(cur);
        if (!isClose && !shrink && qty * price < symMin) continue;  // too small once rounded down: refused as well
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
