#include "indicators/elliott.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>

#include "indicators/levels.hpp"

namespace cw::elliott {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
using levels::Swing;

// A swing seen from one side: v = dir x price, so an impulse down reads like one up.
struct P {
    size_t bar = 0;
    double v = 0;
};

// A setup waiting for its close, in real prices.
struct Wait {
    Setup kind = Setup::Wave3;
    int dir = 0;                  // the trade's side
    double trigger = 0;           // a close beyond it (on the trade's side) fires
    double invalid = 0;           // a close beyond it the other way ends the setup
    size_t expire = 0;            // last bar it may fire on
    double stop = 0, target = 0;  // the trade's levels
    std::pair<size_t, int> key;   // its count: start bar and impulse direction
    std::vector<std::pair<size_t, double>> used;  // the swings it stands on
};

}  // namespace

const char* name(Setup s) {
    switch (s) {
        case Setup::Wave3: return "Wave 3";
        case Setup::Wave5: return "Wave 5";
        case Setup::FiveWaves: return "Five waves done";
        case Setup::Abc: return "ABC done";
    }
    return "";
}

Out detect(const std::vector<Candle>& c, const Params& pIn) {
    Params p = pIn;
    p.swing = std::max(1, p.swing);
    p.minWave = std::max(0.0, p.minWave);
    const size_t n = c.size();
    Out o;
    for (int k = 0; k < kSetups; ++k) {
        o.signal[k].assign(n, 0.0);
        o.stop[k].assign(n, kNaN);
        o.target[k].assign(n, kNaN);
    }
    o.any.assign(n, 0.0);
    o.anyStop.assign(n, kNaN);
    o.anyTarget.assign(n, kNaN);
    if (n == 0) return o;
    std::vector<double> h(n), l(n), cl(n);
    for (size_t i = 0; i < n; ++i) {
        h[i] = c[i].h;
        l[i] = c[i].l;
        cl[i] = c[i].c;
    }
    const auto atr = levels::wilderAtr(h, l, cl, 14);
    levels::ZigZag zz(p.swing);
    std::vector<Wait> waits;
    struct Item {
        Count count;
        bool keep = false;
    };
    std::map<std::pair<size_t, int>, Item> items;
    std::set<std::pair<std::pair<size_t, int>, int>> fired;  // (count, setup) that already traded

    auto fire = [&](Setup kind, int dir, double stop, double target, std::pair<size_t, int> key, size_t i) {
        const int k = static_cast<int>(kind);
        if (!fired.insert({key, k}).second) return;
        if (o.signal[k][i] != 0) return;  // one per setup and bar
        o.signal[k][i] = dir;
        o.stop[k][i] = stop;
        o.target[k][i] = target;
        Item& it = items[key];
        it.keep = true;
        it.count.signalBar = i;
        it.count.text = std::string(name(kind)) + (dir > 0 ? " (long)" : " (short)");
    };
    auto stands = [&](const Wait& w) {
        for (const auto& [bar, price] : w.used) {
            bool found = false;
            for (size_t k = zz.list.size(); k-- > 0 && !found;) {
                if (zz.list[k].bar < bar) break;
                found = zz.list[k].bar == bar && zz.list[k].price == price;
            }
            if (!found) return false;
        }
        return true;
    };
    // Record a count's swings (the longer, newer list wins).
    auto record = [&](std::pair<size_t, int> key, const std::vector<const Swing*>& sw, const char* const* labels, bool complete) {
        Item& it = items[key];
        if (sw.size() < it.count.bars.size()) return;
        it.count.dir = key.second;
        it.count.bars.clear();
        it.count.prices.clear();
        it.count.labels.clear();
        for (size_t k = 0; k < sw.size(); ++k) {
            it.count.bars.push_back(sw[k]->bar);
            it.count.prices.push_back(sw[k]->price);
            it.count.labels.emplace_back(labels[k]);
        }
        if (complete) {
            it.keep = true;
            if (it.count.text.empty() || it.count.text.rfind("Wave", 0) == 0)
                it.count.text = key.second > 0 ? "5 waves up" : "5 waves down";
        }
    };
    static const char* const kLabels[] = {"", "1", "2", "3", "4", "5", "A", "B", "C"};

    for (size_t i = 0; i < n; ++i) {
        // 1) Setups waiting for this close.
        for (auto it = waits.begin(); it != waits.end();) {
            const double x = it->dir * cl[i];
            if (x > it->dir * it->trigger) {
                fire(it->kind, it->dir, it->stop, it->target, it->key, i);
                it = waits.erase(it);
            } else if (x < it->dir * it->invalid || i > it->expire) {
                it = waits.erase(it);
            } else {
                ++it;
            }
        }
        // 2) New swings, new setups.
        if (zz.update(h, l, i)) {
            waits.erase(std::remove_if(waits.begin(), waits.end(), [&](const Wait& w) { return !stands(w); }), waits.end());
            if (std::isfinite(atr[i])) {
                const auto& s = zz.list;
                const size_t m = s.size();
                for (int d : {1, -1}) {
                    // The newest swing must be a low seen from this side for waves 2, 4 and C, a high for 5.
                    auto sw = [&](size_t k) -> const Swing& { return s[m - 1 - k]; };
                    auto V = [&](size_t k) { return P{sw(k).bar, d * sw(k).price}; };
                    auto real = [&](double v) { return d * v; };
                    const bool newestLow = m > 0 && (d > 0 ? !sw(0).high : sw(0).high);
                    const double x = d * cl[i];
                    const double minW = p.minWave * atr[i];
                    // Waves 0-1-2 (newest low = 2).
                    auto wave12 = [&](size_t off, double* w1) {
                        const P L0 = V(off + 2), H1 = V(off + 1), L2 = V(off);
                        *w1 = H1.v - L0.v;
                        if (*w1 < minW || *w1 <= 0) return false;
                        const double r2 = (H1.v - L2.v) / *w1;
                        return r2 >= 0.382 && r2 <= 0.786;
                    };
                    // Waves 0-1-2-3-4 (newest low = 4).
                    auto wave1234 = [&](size_t off, double* w1, double* w3) {
                        if (!wave12(off + 2, w1)) return false;
                        const P H1 = V(off + 3), L2 = V(off + 2), H3 = V(off + 1), L4 = V(off);
                        *w3 = H3.v - L2.v;
                        if (H3.v <= H1.v || *w3 <= 0 || L4.v <= H1.v) return false;
                        return (H3.v - L4.v) / *w3 <= 0.618;
                    };
                    // A whole impulse 0-5 (newest high = 5).
                    auto impulse = [&](size_t off) {
                        double w1 = 0, w3 = 0;
                        if (!wave1234(off + 1, &w1, &w3)) return false;
                        const P H3 = V(off + 2), L4 = V(off + 1), H5 = V(off);
                        if (H5.v <= H3.v) return false;
                        const double w5 = H5.v - L4.v;
                        return !(w3 < w1 && w3 < w5);  // wave 3 is not the shortest
                    };
                    if (newestLow && m >= 3) {
                        double w1 = 0;
                        if (wave12(0, &w1)) {
                            const P L0 = V(2), H1 = V(1), L2 = V(0);
                            const std::pair<size_t, int> key{L0.bar, d};
                            record(key, {&sw(2), &sw(1), &sw(0)}, kLabels, false);
                            if (x < H1.v && !fired.count({key, static_cast<int>(Setup::Wave3)}))
                                waits.push_back({Setup::Wave3, d, real(H1.v), real(L2.v), i + (L2.bar - L0.bar), real(L2.v),
                                                 real(L2.v + 1.618 * w1), key,
                                                 {{sw(2).bar, sw(2).price}, {sw(1).bar, sw(1).price}, {sw(0).bar, sw(0).price}}});
                        }
                    }
                    if (newestLow && m >= 5) {
                        double w1 = 0, w3 = 0;
                        if (wave1234(0, &w1, &w3) && w3 > w1) {
                            const P L0 = V(4), L4 = V(0);
                            const std::pair<size_t, int> key{L0.bar, d};
                            record(key, {&sw(4), &sw(3), &sw(2), &sw(1), &sw(0)}, kLabels, false);
                            fire(Setup::Wave5, d, real(L4.v), real(L4.v + w1), key, i);
                        }
                    }
                    if (!newestLow && m >= 6 && impulse(0)) {
                        const P L0 = V(5), L4 = V(1), H5 = V(0);
                        const std::pair<size_t, int> key{L0.bar, d};
                        record(key, {&sw(5), &sw(4), &sw(3), &sw(2), &sw(1), &sw(0)}, kLabels, true);
                        if (x > L4.v && !fired.count({key, static_cast<int>(Setup::FiveWaves)})) {
                            Wait w{Setup::FiveWaves, -d, real(L4.v), real(H5.v), i + (H5.bar - L0.bar), real(H5.v),
                                   real(H5.v - 0.618 * (H5.v - L0.v)), key, {}};
                            for (size_t k = 0; k < 6; ++k) w.used.push_back({sw(k).bar, sw(k).price});
                            waits.push_back(w);
                        }
                    }
                    if (newestLow && m >= 9 && impulse(3)) {
                        const P L0 = V(8), H5 = V(3), A = V(2), B = V(1), C = V(0);
                        const double lenA = H5.v - A.v, lenC = B.v - C.v;
                        if (B.v < H5.v && lenA > 0 && lenC >= 0.618 * lenA && lenC <= 1.618 * lenA && C.v > L0.v) {
                            const std::pair<size_t, int> key{L0.bar, d};
                            std::vector<const Swing*> all;
                            for (size_t k = 9; k-- > 0;) all.push_back(&sw(k));
                            record(key, all, kLabels, true);
                            if (x < B.v && !fired.count({key, static_cast<int>(Setup::Abc)})) {
                                Wait w{Setup::Abc, d, real(B.v), real(C.v), i + (C.bar - H5.bar), real(C.v), real(H5.v), key, {}};
                                for (size_t k = 0; k < 9; ++k) w.used.push_back({sw(k).bar, sw(k).price});
                                waits.push_back(w);
                            }
                        }
                    }
                }
            }
        }
        // 3) Any setup: its side when they agree.
        int up = 0, dn = 0;
        for (int k = 0; k < kSetups; ++k) {
            if (o.signal[k][i] > 0) ++up;
            if (o.signal[k][i] < 0) ++dn;
        }
        o.any[i] = up && !dn ? 1.0 : dn && !up ? -1.0 : 0.0;
        for (int k = 0; k < kSetups && o.any[i] != 0; ++k)
            if (o.signal[k][i] == o.any[i]) {
                o.anyStop[i] = o.stop[k][i];
                o.anyTarget[i] = o.target[k][i];
                break;
            }
    }
    for (auto& [key, it] : items)
        if (it.keep && !it.count.bars.empty()) o.counts.push_back(std::move(it.count));
    std::sort(o.counts.begin(), o.counts.end(), [](const Count& a, const Count& b) { return a.bars.front() < b.bars.front(); });
    return o;
}

}  // namespace cw::elliott
