#include "indicators/turtle.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>

#include "indicators/levels.hpp"

namespace cw::turtle {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// Index of the highest high (wantHigh) or lowest low of the `len` bars before each bar,
// from bar `len` on (-1 before), with a monotonic queue. Ties take the latest bar.
std::vector<long> extremeBefore(const std::vector<Candle>& c, int len, bool wantHigh) {
    const size_t n = c.size();
    std::vector<long> out(n, -1);
    if (len < 1) return out;
    std::deque<size_t> q;
    auto v = [&](size_t k) { return wantHigh ? c[k].h : -c[k].l; };
    for (size_t i = 0; i < n; ++i) {
        // The window for bar i is [i - len, i - 1]: bar i - 1 joins it now.
        if (i >= 1) {
            const size_t k = i - 1;
            while (!q.empty() && v(q.back()) <= v(k)) q.pop_back();
            q.push_back(k);
        }
        while (!q.empty() && static_cast<long>(q.front()) < static_cast<long>(i) - len) q.pop_front();
        if (i >= static_cast<size_t>(len) && !q.empty()) out[i] = static_cast<long>(q.front());
    }
    return out;
}

}  // namespace

Out compute(const std::vector<Candle>& c, const Params& pIn) {
    Params p = pIn;
    p.entry = std::max(2, p.entry);
    p.exit = std::max(2, p.exit);
    p.failsafe = std::max(2, p.failsafe);
    p.nBars = std::max(2, p.nBars);
    const size_t n = c.size();
    Out o;
    for (Series* s : {&o.entryHigh, &o.entryLow, &o.exitHigh, &o.exitLow, &o.lastWon}) s->assign(n, kNaN);
    for (Series* s : {&o.breakout, &o.filtered, &o.soup, &o.soupPlusOne}) s->assign(n, 0.0);
    if (n == 0) return o;

    std::vector<double> h(n), l(n), cl(n);
    for (size_t i = 0; i < n; ++i) {
        h[i] = c[i].h;
        l[i] = c[i].l;
        cl[i] = c[i].c;
    }
    o.n = levels::wilderAtr(h, l, cl, p.nBars);

    const auto eHi = extremeBefore(c, p.entry, true), eLo = extremeBefore(c, p.entry, false);
    const auto xHi = extremeBefore(c, p.exit, true), xLo = extremeBefore(c, p.exit, false);
    const auto fHi = extremeBefore(c, p.failsafe, true), fLo = extremeBefore(c, p.failsafe, false);
    for (size_t i = 0; i < n; ++i) {
        if (eHi[i] >= 0) o.entryHigh[i] = c[eHi[i]].h;
        if (eLo[i] >= 0) o.entryLow[i] = c[eLo[i]].l;
        if (xHi[i] >= 0) o.exitHigh[i] = c[xHi[i]].h;
        if (xLo[i] >= 0) o.exitLow[i] = c[xLo[i]].l;
    }

    // The last breakout as a trade on paper: in at its close, out at 2 N or the exit channel.
    struct Paper {
        int dir = 0;
        double entry = 0, stop = 0;
    } paper;
    double lastWon = kNaN;
    bool skipped = false;  // the last System 1 breakout was skipped: the failsafe breakout is armed

    for (size_t i = 0; i < n; ++i) {
        const bool ready = eHi[i] >= 0 && std::isfinite(o.n[i]);
        // 1) The paper trade: its stop inside the bar, then its exit channel on the close.
        if (paper.dir != 0) {
            const bool L = paper.dir > 0;
            if (L ? c[i].l <= paper.stop : c[i].h >= paper.stop) {
                lastWon = 0;
                paper.dir = 0;
            } else if (xLo[i] >= 0 && (L ? cl[i] < o.exitLow[i] : cl[i] > o.exitHigh[i])) {
                lastWon = (cl[i] - paper.entry) * paper.dir > 0 ? 1 : 0;
                paper.dir = 0;
            }
        }
        if (ready) {
            int d = cl[i] > o.entryHigh[i] ? 1 : cl[i] < o.entryLow[i] ? -1 : 0;
            o.breakout[i] = d;
            if (d != 0 && paper.dir == -d) {  // only with an exit channel longer than the entry one
                lastWon = (cl[i] - paper.entry) * paper.dir > 0 ? 1 : 0;
                paper.dir = 0;
            }
            if (d != 0 && paper.dir == 0) {  // a new breakout
                if (lastWon == 1) {
                    skipped = true;
                } else {
                    o.filtered[i] = d;
                    skipped = false;
                }
                paper = {d, cl[i], cl[i] - d * 2.0 * o.n[i]};
            }
            if (o.filtered[i] == 0 && skipped && fHi[i] >= 0) {
                int f = cl[i] > c[fHi[i]].h ? 1 : cl[i] < c[fLo[i]].l ? -1 : 0;
                if (f != 0) {
                    o.filtered[i] = f;
                    skipped = false;
                }
            }
            // 2) Turtle Soup: a new low whose previous low is 4+ bars old, closed back above it.
            const bool newLow = c[i].l < o.entryLow[i] && static_cast<long>(i) - eLo[i] >= 4;
            const bool newHigh = c[i].h > o.entryHigh[i] && static_cast<long>(i) - eHi[i] >= 4;
            const int soup = (newLow && cl[i] > o.entryLow[i] ? 1 : 0) - (newHigh && cl[i] < o.entryHigh[i] ? 1 : 0);
            o.soup[i] = soup;
            // Soup Plus One: yesterday's new low (previous low 3+ bars old) closed at or below it,
            // today closes back above it.
            if (i >= 1 && eLo[i - 1] >= 0) {
                const size_t y = i - 1;
                const double prevLow = o.entryLow[y], prevHigh = o.entryHigh[y];
                const bool dn = c[y].l < prevLow && static_cast<long>(y) - eLo[y] >= 3 && cl[y] <= prevLow && cl[i] > prevLow;
                const bool up = c[y].h > prevHigh && static_cast<long>(y) - eHi[y] >= 3 && cl[y] >= prevHigh && cl[i] < prevHigh;
                o.soupPlusOne[i] = (dn ? 1 : 0) - (up ? 1 : 0);
            }
        }
        o.lastWon[i] = lastWon;
    }
    return o;
}

}  // namespace cw::turtle
