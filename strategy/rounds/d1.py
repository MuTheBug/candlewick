# eighteenth search (PROTOCOL18.md): how a small account changes the positions it holds, with Bybit's smallest order of 5 USDT
# usage: UNI=all DATA=data/new END=2026-12-22 PART=1|2 d1.py choose|sides (2021-07..2023-12 | 2024) | UNI=small DATA=data/new END=2026-12-22 d1.py test|around (2025-01..2026-12)
import os, sys, time; ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]; t0 = time.time()
import numpy as np, pandas as pd, rounds.b1 as B1; from multiprocessing import get_context
Q = B1.Q; APP, NEW = {}, dict(even=.5)
def pick(w, eq, mn, big, k, q, stay=0., x0=.25, up=.1):      # b1.pick; stay: a small position that is held already counts for so much more when the places are given out, and may be so much smaller
    t = w * eq; a = np.abs(t); lim = np.where((w > 0) | big, .25 * k, np.maximum(.05 * k, np.minimum(up, mn / eq))) * eq; out = np.where(a >= mn, t, 0.); held = np.sign(q) == np.sign(t); rank = a * (1 + stay * held); low = x0 * mn / (1 + stay * held)
    for s in (1, -1):
        j = np.where((np.sign(t) == s) & (a < mn) & (a >= low) & (mn <= lim * 1.001))[0]; j = j[np.argsort(-rank[j])]; left = a[(np.sign(t) == s) & (a < mn)].sum()
        for i in j:
            if left < mn[i] * .5: break
            out[i] = s * mn[i]; left -= mn[i]
    gap = t.sum() - out.sum(); s = np.sign(gap); j = np.where((np.sign(t) == s) & (out == 0) & (mn <= lim * 1.001))[0]
    for i in j[np.argsort(-rank[j])]:
        if abs(gap) < .5 * mn[i] or a[i] < .05 * mn[i]: break
        out[i] = s * mn[i]; gap -= s * mn[i]
    s = -np.sign(gap); j = np.where((np.sign(out) == s) & (np.abs(out) <= mn * 1.001))[0]
    for i in j[np.argsort(rank[j])]:
        if abs(gap) < .5 * mn[i]: break
        gap += out[i]; out[i] = 0.
    return out
def small(X, W, k, money, a, b, near=1., band=.2, trim=False, stay=0., even=0., cuts=False, costs="limit", look=None):      # b1.small. near: a position grows by one smallest order once so much of one is missing; trim: it may be cut by less than one; even: where a side (long, short) holds less than the strategy wants of it, its coins that miss at least so much of a smallest order grow by one, the most missing first, until the side has its share; cuts: the same the other way round
    G = X["G"]; cb, cs = X["P"][costs]; T = np.where((G["t"] >= a) & (G["t"] < b))[0]; N = W.shape[1]; lot = np.zeros(N); lot[G["btc"]], lot[G["eth"]] = .001, .01; q = np.zeros(N); out = []; n = np.zeros(4); gross = []
    for t in T:
        px, mn = Q.orders(G, t, lot); w = np.where(np.isfinite(G["pf"][t]), np.nan_to_num(W[t]), 0.); g = pick(w, money, mn, lot > 0, k, q, stay); d = g - q; grow = np.abs(g) > np.abs(q); same = (q != 0) & (np.sign(q) == np.sign(g)); far = np.abs(d) > band * np.abs(g)
        go = np.where(g == 0, q != 0, np.where(~same, True, far & (np.abs(d) >= np.where(grow, near * mn, 0. if trim else mn)))); aim = np.where(grow & same & (np.abs(d) < mn), q + np.sign(g) * mn, g)
        new = np.where(go, np.where(lot > 0, np.sign(aim) * np.floor(np.abs(aim) / np.maximum(lot * px, 1e-9) + 1e-6) * lot * px, aim), q)
        if even: new = fill(new, q, g, mn, go, same, even, cuts, lot * px)
        if look is not None: look.append(new.copy())      # what it holds in each hour, for rounds/f1.py
        e = new - q; c = np.where(e > 0, e * cb[t], -e * cs[t]).sum(); n += (new != 0).sum(), (e != 0).sum() * 24, np.abs(e).sum() / money * 24, np.abs(new / money - w).sum(); gross.append(np.abs(new).sum() / money)
        pnl = (new * (G["r"][t] - G["pay"][t])).sum() - c; out.append(pnl / money); q = new * (1 + G["r"][t]) * (money / max(money + pnl, 1.))
    return pd.Series(out, G["t"][T]), n / len(T), np.array(gross)
def fill(new, q, g, mn, go, same, even, cuts, step):      # each side up to its share by whole smallest orders
    new = new.copy(); a, b = np.abs(g), np.abs(q); free = same & ~go
    for s in (1, -1):
        gap = a[np.sign(g) == s].sum() - np.abs(new[np.sign(new) == s]).sum(); m = (a - b) / mn; j = np.where(free & (np.sign(g) == s) & (m >= even))[0]
        for i in j[np.argsort(-m[j])]:
            if gap < .5 * mn[i]: break
            new[i] += s * mn[i]; gap -= mn[i]
        if cuts:
            j = np.where(free & (np.sign(g) == s) & (-m >= even) & (b >= 1.5 * mn))[0]
            for i in j[np.argsort(m[j])]:
                if -gap < .5 * mn[i]: break
                new[i] -= s * mn[i]; gap += mn[i]
    return new
def month(d): return np.exp(np.log1p(d.resample("MS").apply(lambda x: (1 + x).prod() - 1)).mean()) - 1      # as in the tests before
def fall(d): u = (1 + d).cumprod(); return float((u / np.maximum(u.cummax(), 1.) - 1).min())
def sharpe(d): return d.mean() / d.std() * 365.25 ** .5
def days(h): return (1 + h).resample("D").prod() - 1
def tell(d, n, g): return f"{month(d):+.1%} a month, Sharpe {sharpe(d):5.2f}, worst fall {fall(d):.0%} | {n[0]:.0f} coins, {n[1]:.0f} orders a day, traded {n[2]:.1f}x a day, {n[3]:.2f}x beside the wish, holds {g.mean():.2f}x (at most {g.max():.2f}x)"
def one(a): (k, money, name, set_, costs) = a; h, n, g = small(_X, _W[k], k, money, _A, _B, costs=costs, **set_); return a, h, n, g
if __name__ == "__main__":
    global _X, _W, _A, _B; test = ARGS[0] in ("test", "around")
    if test:
        import rounds.c2 as C, rounds.w21 as T; _X, p = C.load(("1",)); _A, _B = "2025-01-01", "2026-12-22"; _W = {k: C.weights(_X, p["1"], 1.5e6, k) for k in (2., 1.)}
        J = [(2., m, n, s, "limit") for m in (200., 100., 500., 1000., 5000.) for n, s in (("app", APP), ("new", NEW))] + [(1., 200., n, s, "limit") for n, s in (("app", APP), ("new", NEW))] + [(2., 200., n, s, "2 bps through") for n, s in (("app", APP), ("new", NEW))]
        if ARGS[0] == "around": J = [(2., m, n, s, "limit") for m in (120., 150., 180., 220., 250., 300., 350., 400.) for n, s in (("app", APP), ("new", NEW))]
    else:
        _X, p = B1.load(int(os.environ["PART"])); _A, _B = _X["A"], _X["B"]; _W = {2.: B1.book(_X, p, 2.)}; S = [("as it is", {}), ("near .5", dict(near=.5)), ("near .35", dict(near=.35)), ("near .65", dict(near=.65)), ("near .5, band 0", dict(near=.5, band=0.)), ("near .5, band .1", dict(near=.5, band=.1)), ("near .5, band .3", dict(near=.5, band=.3)), ("trim", dict(trim=True)), ("trim, near .5", dict(trim=True, near=.5)), ("stay 1", dict(stay=1.))]
        J = [(2., 200., n, s, "limit") for n, s in S] + [(2., 5000., f"band {b}", dict(band=b), "limit") for b in (.2, .1, 0.)]
    if ARGS[0] == "sides": J = [(2., 200., n, s, "limit") for n, s in (("as it is", {}), ("even .5", dict(even=.5)), ("even .3", dict(even=.3)), ("even .15", dict(even=.15)), ("even .5, cuts", dict(even=.5, cuts=True)), ("even .3, cuts", dict(even=.3, cuts=True)), ("even .3, cuts, .1", dict(even=.3, cuts=True, band=.1)), ("even .3, .1", dict(even=.3, band=.1)))]
    print(_A, _B, round(time.time() - t0), "s", flush=True); O = {}
    with get_context("fork").Pool(4 if test else 2) as P:
        for (k, money, name, _, costs), h, n, g in P.imap(one, J):
            d = days(h); O[k, money, name, costs] = (d, g); u = d[:"2026-11-30"]; print(f"{'Max' if k == 2 else 'Normal'} ${money:<5,.0f} {name:17s} {costs:14s} {tell(u, n, g)}" + (f" | 2025 {month(u['2025']):+.1%}, 2026 {month(u['2026']):+.1%}, Jun-Nov 2026 {month(u['2026-06':]):+.1%}, 1-21 Dec {(1 + d['2026-12':]).prod() - 1:+.1%}" if test else ""), flush=True)
    if ARGS[0] == "around":      # one account's rounding is one throw of the dice: the same for all sizes together
        old = pd.read_pickle("data/d1_test.pkl"); big = np.log1p(old[2., 5000., "app", "limit"][0][:"2026-11-30"]); O.update({k: v for k, v in old.items() if k[0] == 2. and k[1] < 5000 and k[3] == "limit"}); L = {k: np.log1p(v[0][:"2026-11-30"]) for k, v in O.items()}
        for lo, hi in ((100, 160), (170, 260), (290, 410), (170, 410), (490, 1100)):
            m = sorted({k[1] for k in L if lo <= k[1] <= hi}); a, b = (pd.concat([L[2., x, n, "limit"] for x in m], axis=1).mean(axis=1) for n in ("app", "new")); t = lambda x: (lambda w: w.mean() / w.std() * len(w) ** .5)(x.groupby(np.arange(len(x)) // 20).mean()); f = lambda x: np.exp(x.mean() * 30.4375) - 1
            print(f"${m[0]:.0f} to ${m[-1]:.0f} ({len(m)} accounts): {f(a):.1%} a month as it is, {f(b):.1%} new (gain t {t(b - a):+.1f}); $5,000 {f(big):.1%} (against as it is t {t(big - a):+.1f}, against new {t(big - b):+.1f}); worst falls {np.mean([fall(np.expm1(L[2., x, 'app', 'limit'])) for x in m]):.0%} | {np.mean([fall(np.expm1(L[2., x, 'new', 'limit'])) for x in m]):.0%}", flush=True)
    elif test:
        pd.to_pickle(O, "data/d1_test.pkl")
        for c in ("limit", "2 bps through"): a, b = (O[2., 200., n, c][0][:"2026-11-30"] for n in ("app", "new")); print(f"$200 at Max, {c}: gain in Sharpe {sharpe(b) - sharpe(a):+.2f}, at equal volatility {T.luck(b, a)[0]:+.2f}, luck p {T.luck(b, a)[1]:.4f}")
    print(round(time.time() - t0), "s")
