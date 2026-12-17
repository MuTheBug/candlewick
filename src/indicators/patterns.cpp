#include "indicators/patterns.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include "indicators/levels.hpp"

namespace cw::patterns {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
using levels::Swing;

Line through(const Swing& p, const Swing& q, size_t x0) {
    Line l;
    l.x0 = x0;
    l.b = q.bar == p.bar ? 0.0 : (q.price - p.price) / (static_cast<double>(q.bar) - static_cast<double>(p.bar));
    l.a = p.price + l.b * (static_cast<double>(x0) - static_cast<double>(p.bar));
    return l;
}

Line flat(double y, size_t x0) {
    Line l;
    l.a = y;
    l.x0 = x0;
    return l;
}

// What a detector sees: the swings known at bar i, its ATR and the settings.
struct Ctx {
    const std::vector<Candle>& c;
    const std::vector<Swing>& s;
    const Params& p;
    size_t i;
    double atr;
    double tol() const { return p.tol * atr; }
    double minHeight() const { return p.minHeight * atr; }
    const Swing& back(size_t k) const { return s[s.size() - 1 - k]; }  // 0 = newest
};

Pattern make(Kind k, std::initializer_list<const Swing*> sw, size_t from, Line up, Line lo, double height, size_t i) {
    Pattern pt;
    pt.kind = k;
    for (const Swing* s : sw) {
        pt.bars.push_back(s->bar);
        pt.prices.push_back(s->price);
    }
    pt.from = from;
    pt.formed = pt.end = i;
    pt.upper = up;
    pt.lower = lo;
    pt.height = height;
    return pt;
}

// Every close from the pattern's start to now within its lines: up to its last swing
// within the tolerance, after it strictly (it has not broken out yet).
bool contained(const Pattern& pt, const Ctx& x) {
    const size_t last = pt.bars.back();
    for (size_t k = pt.from; k <= x.i; ++k) {
        const double slack = k <= last ? x.tol() : 0.0;
        const double cl = x.c[k].c;
        if (cl > pt.upper.at(k) + slack || cl < pt.lower.at(k) - slack) return false;
    }
    return true;
}

std::optional<Pattern> wedgeOrTriangle(const Ctx& x, bool wantWedge) {
    if (x.s.size() < 4) return std::nullopt;
    const Swing *q0 = &x.back(3), *q1 = &x.back(2), *q2 = &x.back(1), *q3 = &x.back(0);
    const Swing *h1 = q0->high ? q0 : q1, *h2 = q0->high ? q2 : q3;
    const Swing *l1 = q0->high ? q1 : q0, *l2 = q0->high ? q3 : q2;
    const size_t x0 = q0->bar;
    const Line up = through(*h1, *h2, x0), lo = through(*l1, *l2, x0);
    const double w0 = up.at(x0) - lo.at(x0), w1 = up.at(x.i) - lo.at(x.i);
    if (w0 < x.minHeight() || !(w1 < 0.8 * w0) || !(w1 > 0.1 * w0)) return std::nullopt;
    // How far each line moves across the pattern: a flat side stays within the tolerance from
    // the first swing to the last, not just between its own two.
    const double span = static_cast<double>(q3->bar - x0);
    const double t = x.tol(), dh = up.b * span, dl = lo.b * span;
    const bool upFlat = std::fabs(dh) <= t, loFlat = std::fabs(dl) <= t;
    Kind k = Kind::None;
    if (upFlat && dl > t) k = Kind::AscendingTriangle;
    else if (loFlat && dh < -t) k = Kind::DescendingTriangle;
    else if (dh < -t && dl > t) k = Kind::SymmetricalTriangle;
    else if (dh < -t && dl < -t) k = Kind::FallingWedge;  // narrowing, so the highs fall faster
    else if (dh > t && dl > t) k = Kind::RisingWedge;
    if (k == Kind::None || (familyOf(k) == Family::Wedge) != wantWedge) return std::nullopt;
    Pattern pt = make(k, {q0, q1, q2, q3}, x0, up, lo, w0, x.i);
    if (!contained(pt, x)) return std::nullopt;
    return pt;
}

std::optional<Pattern> doubleTopBottom(const Ctx& x) {
    if (x.s.size() < 4) return std::nullopt;
    const Swing &prior = x.back(3), &a = x.back(2), &mid = x.back(1), &b = x.back(0);
    if (std::fabs(b.price - a.price) > x.tol()) return std::nullopt;
    Pattern pt;
    if (!b.high) {  // two lows, the high between them is the neckline, and it came from above
        const double height = mid.price - std::min(a.price, b.price);
        if (height < x.minHeight() || !(prior.price > mid.price)) return std::nullopt;
        pt = make(Kind::DoubleBottom, {&a, &mid, &b}, a.bar, flat(mid.price, a.bar), through(a, b, a.bar), height, x.i);
    } else {
        const double height = std::max(a.price, b.price) - mid.price;
        if (height < x.minHeight() || !(prior.price < mid.price)) return std::nullopt;
        pt = make(Kind::DoubleTop, {&a, &mid, &b}, a.bar, through(a, b, a.bar), flat(mid.price, a.bar), height, x.i);
    }
    if (!contained(pt, x)) return std::nullopt;
    return pt;
}

std::optional<Pattern> headShoulders(const Ctx& x) {
    if (x.s.size() < 5) return std::nullopt;
    const Swing &s0 = x.back(4), &s1 = x.back(3), &s2 = x.back(2), &s3 = x.back(1), &s4 = x.back(0);
    const double dir = s4.high ? 1.0 : -1.0;  // +1: a top (bearish), -1: an inverse one
    const Line neck = through(s1, s3, s0.bar);
    const double headH = dir * (s2.price - neck.at(s2.bar));
    const double excess = dir * (s2.price - (dir > 0 ? std::max(s0.price, s4.price) : std::min(s0.price, s4.price)));
    if (headH < x.minHeight() || excess < x.tol()) return std::nullopt;
    if (std::fabs(s0.price - s4.price) > std::max(x.tol(), 0.5 * excess)) return std::nullopt;
    if (dir * (s0.price - neck.at(s0.bar)) < 0.3 * headH || dir * (s4.price - neck.at(s4.bar)) < 0.3 * headH)
        return std::nullopt;
    if (std::fabs(s3.price - s1.price) > 0.5 * headH) return std::nullopt;
    Pattern pt = dir > 0 ? make(Kind::HeadShoulders, {&s0, &s1, &s2, &s3, &s4}, s0.bar, flat(s2.price, s0.bar), neck,
                                headH, x.i)
                         : make(Kind::InverseHeadShoulders, {&s0, &s1, &s2, &s3, &s4}, s0.bar, neck,
                                flat(s2.price, s0.bar), headH, x.i);
    if (!contained(pt, x)) return std::nullopt;
    return pt;
}

std::optional<Pattern> flag(const Ctx& x) {
    const size_t n = x.s.size();
    if (n < 3) return std::nullopt;
    // A bull flag ends on its pullback low (the flag is a box under the pole's top) or on a
    // lower high after it (the flag is a falling channel); a bear flag is the mirror.
    for (int withLast = 0; withLast < 2; ++withLast) {
        const size_t k = withLast ? 1 : 0;
        if (n < 3 + k) continue;
        const Swing &base = x.back(2 + k), &top = x.back(1 + k), &pull = x.back(k);
        const double dir = top.high ? 1.0 : -1.0;
        if (withLast) {  // the flag's second swing: below the pole's top, above the pullback
            const Swing& last = x.back(0);
            if (dir * (last.price - top.price) >= 0 || dir * (last.price - pull.price) <= 0) continue;
        }
        const double pole = dir * (top.price - base.price);
        const double poleBars = std::max<double>(1.0, static_cast<double>(top.bar - base.bar));
        if (pole < 2 * x.minHeight() || pole / poleBars < 0.25 * x.atr) continue;
        const double retrace = dir * (top.price - pull.price);
        if (retrace < 0.1 * pole || retrace > 0.5 * pole) continue;
        const size_t lastBar = x.back(0).bar;
        if (static_cast<double>(lastBar - top.bar) > 2 * poleBars) continue;
        Line edge = withLast ? through(top, x.back(0), top.bar) : flat(top.price, top.bar);
        Line other = edge;
        other.a = pull.price - edge.b * (static_cast<double>(pull.bar) - static_cast<double>(top.bar));
        Pattern pt = withLast
                         ? make(dir > 0 ? Kind::BullFlag : Kind::BearFlag, {&base, &top, &pull, &x.back(0)}, top.bar,
                                dir > 0 ? edge : other, dir > 0 ? other : edge, pole, x.i)
                         : make(dir > 0 ? Kind::BullFlag : Kind::BearFlag, {&base, &top, &pull}, top.bar,
                                dir > 0 ? edge : other, dir > 0 ? other : edge, pole, x.i);
        if (contained(pt, x)) return pt;
    }
    return std::nullopt;
}

std::optional<Pattern> find(Family f, const Ctx& x) {
    switch (f) {
        case Family::Wedge: return wedgeOrTriangle(x, true);
        case Family::Triangle: return wedgeOrTriangle(x, false);
        case Family::Double: return doubleTopBottom(x);
        case Family::HeadShoulders: return headShoulders(x);
        case Family::Flag: return flag(x);
    }
    return std::nullopt;
}

// A pattern stands while each of its swings is still in the list (the newest swing can
// be replaced by a more extreme one).
bool stands(const Pattern& pt, const std::vector<Swing>& s) {
    for (size_t k = 0; k < pt.bars.size(); ++k) {
        bool found = false;
        for (size_t q = s.size(); q-- > 0 && s[q].bar >= pt.bars.front();)
            if (s[q].bar == pt.bars[k] && s[q].price == pt.prices[k]) found = true;
        if (!found) return false;
    }
    return true;
}

}  // namespace

const char* name(Kind k) {
    switch (k) {
        case Kind::None: return "None";
        case Kind::FallingWedge: return "Falling wedge";
        case Kind::RisingWedge: return "Rising wedge";
        case Kind::AscendingTriangle: return "Ascending triangle";
        case Kind::DescendingTriangle: return "Descending triangle";
        case Kind::SymmetricalTriangle: return "Symmetrical triangle";
        case Kind::DoubleBottom: return "Double bottom";
        case Kind::DoubleTop: return "Double top";
        case Kind::InverseHeadShoulders: return "Inverse head and shoulders";
        case Kind::HeadShoulders: return "Head and shoulders";
        case Kind::BullFlag: return "Bull flag";
        case Kind::BearFlag: return "Bear flag";
    }
    return "?";
}

const char* name(Family f) {
    switch (f) {
        case Family::Wedge: return "Wedges";
        case Family::Triangle: return "Triangles";
        case Family::Double: return "Double tops / bottoms";
        case Family::HeadShoulders: return "Head and shoulders";
        case Family::Flag: return "Flags";
    }
    return "?";
}

Family familyOf(Kind k) {
    switch (k) {
        case Kind::FallingWedge:
        case Kind::RisingWedge: return Family::Wedge;
        case Kind::AscendingTriangle:
        case Kind::DescendingTriangle:
        case Kind::SymmetricalTriangle: return Family::Triangle;
        case Kind::DoubleBottom:
        case Kind::DoubleTop: return Family::Double;
        case Kind::InverseHeadShoulders:
        case Kind::HeadShoulders: return Family::HeadShoulders;
        default: return Family::Flag;
    }
}

int expectedDir(Kind k) {
    switch (k) {
        case Kind::FallingWedge:
        case Kind::AscendingTriangle:
        case Kind::DoubleBottom:
        case Kind::InverseHeadShoulders:
        case Kind::BullFlag: return 1;
        case Kind::SymmetricalTriangle:
        case Kind::None: return 0;
        default: return -1;
    }
}

Out detect(const std::vector<Candle>& c, const Params& p) {
    const size_t n = c.size();
    Out o;
    o.signal.assign(n, kNaN);
    for (auto& f : o.family) f.assign(n, kNaN);
    o.kind.assign(n, kNaN);
    o.upper.assign(n, kNaN);
    o.lower.assign(n, kNaN);
    std::vector<double> h(n), l(n), cl(n);
    for (size_t i = 0; i < n; ++i) {
        h[i] = c[i].h;
        l[i] = c[i].l;
        cl[i] = c[i].c;
    }
    const levels::Series atr = levels::wilderAtr(h, l, cl, 14);
    levels::ZigZag zz(p.swing);
    const size_t minWait = 2 * static_cast<size_t>(std::max(1, p.swing));
    std::array<std::optional<Pattern>, kFamilies> live;
    double volSum = 0;  // volume of the 20 bars before i
    for (size_t i = 0; i < n; ++i) {
        const double a = atr[i];
        const bool ready = std::isfinite(a) && a > 0;
        const double vavg = i >= 20 ? volSum / 20.0 : kNaN;
        // 1. Breakouts of the patterns formed before this bar.
        std::array<int, kFamilies> fired{};
        long brokeNow = -1;  // index in o.patterns of the first pattern to break out on this bar
        for (int f = 0; f < kFamilies; ++f) {
            if (!live[f]) continue;
            Pattern& pt = *live[f];
            const double up = pt.upper.at(i), lo = pt.lower.at(i), x = c[i].c;
            const int want = expectedDir(pt.kind);
            const double t = p.tol * (ready ? a : 0.0);
            int brk = x > up && want >= 0 ? 1 : x < lo && want <= 0 ? -1 : 0;
            bool dead = false;
            if (brk != 0 && p.volume > 0 && !(c[i].v >= p.volume * vavg)) {
                brk = 0;
                dead = true;  // a breakout on thin volume: the pattern is spent
            }
            if (brk != 0) {
                pt.dir = brk;
                pt.end = i;
                o.patterns.push_back(pt);
                if (brokeNow < 0) brokeNow = static_cast<long>(o.patterns.size()) - 1;
                fired[static_cast<size_t>(f)] = brk;
                live[f].reset();
                continue;
            }
            if ((want > 0 && x < lo - t) || (want < 0 && x > up + t)) dead = true;
            const size_t wait = std::max(minWait, pt.bars.back() - pt.bars.front());
            if (i > pt.formed + wait) dead = true;
            const Family fam = familyOf(pt.kind);
            if (fam == Family::Wedge || fam == Family::Triangle) {
                const double w0 = pt.upper.at(pt.from) - pt.lower.at(pt.from);
                if (up - lo <= 0.1 * w0) dead = true;
            }
            if (dead) live[f].reset();
        }
        if (ready) {
            int sum = 0, any = 0;
            Kind first = Kind::None;
            for (int f = 0; f < kFamilies; ++f) {
                o.family[static_cast<size_t>(f)][i] = fired[static_cast<size_t>(f)];
                sum += fired[static_cast<size_t>(f)];
                any += fired[static_cast<size_t>(f)] != 0;
            }
            if (brokeNow >= 0) first = o.patterns[static_cast<size_t>(brokeNow)].kind;
            // Two families breaking opposite ways on one bar cancel out.
            o.signal[i] = sum > 0 ? 1 : sum < 0 ? -1 : 0;
            o.kind[i] = any && sum != 0 ? static_cast<double>(first) : 0.0;
        }
        // 2. Swings confirmed by this close, and the patterns they complete.
        if (zz.update(h, l, i)) {
            for (auto& lp : live)
                if (lp && !stands(*lp, zz.list)) lp.reset();
            if (ready) {
                const Ctx x{c, zz.list, p, i, a};
                for (int f = 0; f < kFamilies; ++f)
                    if (auto pt = find(static_cast<Family>(f), x)) live[f] = std::move(*pt);
            }
        }
        // 3. The newest waiting pattern's lines (the one that just broke out on this bar
        // when none waits).
        const Pattern* show = nullptr;
        for (const auto& lp : live)
            if (lp && (!show || lp->formed > show->formed)) show = &*lp;
        if (!show && brokeNow >= 0) show = &o.patterns[static_cast<size_t>(brokeNow)];
        if (show) {
            o.upper[i] = show->upper.at(i);
            o.lower[i] = show->lower.at(i);
        }
        volSum += c[i].v;
        if (i >= 20) volSum -= c[i - 20].v;
    }
    for (auto& lp : live)
        if (lp) {
            lp->end = n ? n - 1 : 0;
            o.patterns.push_back(*lp);
        }
    return o;
}

}  // namespace cw::patterns
