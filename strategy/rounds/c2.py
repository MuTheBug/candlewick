# seventeenth search: THE TEST of PROTOCOL17.md, 2025-01..2026-11, December to the 21st beside it. The app 0.27.0 (coins over $1M a day looked at, over $1.5M traded) against the same app with a floor of $0.5M, and, only if that passes, of $0.3M. Run once for each step.
# usage: UNI=small DATA=data/new END=2026-12-22 c2.py make (once: what the simulator needs -> data/c2.pkl) | c2.py test .5 | c2.py test .3      (first: c1.py 1, c1.py .5, c1.py .3)
import os, sys, time, pickle; os.environ.setdefault("UNI", "small"); os.environ.setdefault("DATA", "data/new"); ARGS = sys.argv[1:]; sys.argv = ["x"]
import numpy as np, pandas as pd, tails as TL, limits as L, engine2 as E2, second_trade as ST, rounds.w21 as T, rounds.z1 as Z1, rounds.z16 as Z16, rounds.z20 as Z20, rounds.z33 as Z33, rounds.z36 as Y, rounds.z41 as Z41
END, A, B, LAST = "2026-12-22", "2025-01-01", "2026-12-22", "2026-11-30"; F, C = "data/c2.pkl", "data/c2_costs.npz"; LEVEL = dict(Normal=1., Max=2.); EXTRA = 1e-3
def _cost(a): Z16.E2.T0 = pd.Timestamp(_G["t"][0]) - pd.Timedelta(hours=1); return Z16.part(_G, *a, Z20.RULES)      # part counts the hours from the first of all data, this grid begins later (the first run of the test had missed that: every order at market)
def make():      # as z33.make(3), for the coins over $0.3M a day
    global _G; from multiprocessing import get_context
    t = time.time(); G = ST.grid(END); n0 = G["n"]; bk = ST.book(G); a, b = (int(np.searchsorted(G["t"], pd.Timestamp(x))) for x in (A, B)); b = min((b + 24) // 24 * 24, n0); lo = max(0, (a + 1 - 24 * 150) // 24 * 24); keep = Z1.universe(G, 600, 3e5)[a:b].any(0) | (np.abs(bk[a:b]) > 0).any(0); keep[[G["btc"], G["eth"]]] = True; g = Z20.cut(G, lo, keep); m = b - lo; g = {q: g[q][:m] for q in Z33.KEEP + ("slip",)} | {"n": m, "syms": g["syms"]}; g["btc"], g["eth"] = [list(g["syms"]).index(s) for s in ("BTCUSDT", "ETHUSDT")]; bk = bk[lo:lo + m][:, keep]; syms0 = list(G["syms"]); del G; print("grid", g["U"].shape, round(time.time() - t), "s", flush=True)
    _G = {k: g[k] for k in ("t", "pf", "slip", "syms", "n")}; d = [str(x.date()) for x in pd.date_range(A, B, freq="MS")] + [B]
    with get_context("fork").Pool(4) as P: R = P.map(_cost, list(zip(d, d[1:])), chunksize=1)
    a0 = int(np.searchsorted(g["t"], pd.Timestamp(A))); K = {}
    for i, n in enumerate(("limit", "2 bps through")): x, y = (np.vstack([np.full((a0, len(g["syms"])), np.nan), *[r[i][j] for r in R]]) for j in (0, 1)); x, y = (np.vstack([v, np.full((max(0, m - len(v)), v.shape[1]), np.nan)])[:m] for v in (x, y)); K[n] = tuple(np.where(np.isfinite(v), v, g["cost"]) for v in (x, y))
    z = pickle.load(open("data/z33_3.pkl", "rb")); assert (z["G"]["syms"] == g["syms"]).all() and z["G"]["t"][0] == g["t"][0]; k = slice(a0, min(m, len(z["G"]["t"])))      # the same as in the tests before, where those had them
    for n in K:
        for x, y in zip(K[n], z["P"][n]): x, y, c = x[k], y[k], z["G"]["cost"][k]; w = np.isfinite(x) & np.isfinite(y) & (y != c); e = np.isclose(x[w], y[w], atol=1e-7).mean(); print(f"{n}: {w.mean():.1%} of the hours were counted with limit orders before, alike {e:.2%}; new ones {(np.isfinite(x) & (y == c) & (x != c)).mean():.1%}", flush=True); assert e > .98
    del z; print("costs", round(time.time() - t), "s", flush=True); M = Z16.hourly(g, 5., start=str(g["t"][24 * 125].date())); pickle.dump(dict(G=g, bk=bk, P=K, M=M, A=A, B=B, lo=lo, keep=keep, n0=n0, syms0=syms0, end=END), open(F, "wb"), protocol=5); print("correlations", M[0].shape, round(time.time() - t), "s")
def load(floors):      # the simulator's numbers and the forecasts of each floor; before 2025 (the weeks the book learns its own risk from) those of the last tests for all
    X = pickle.load(open(F, "rb")); G = X["G"]; z = pickle.load(open("data/z33_3.pkl", "rb")); old = Z33.forecast(z, Z41.FROZEN["mix"]); ix = {s: i for i, s in enumerate(z["G"]["syms"])}; c = np.array([ix.get(s, -1) for s in G["syms"]]); assert z["G"]["t"][0] == G["t"][0]; q = np.full(G["U"].shape, np.nan); m = min(len(q), len(old)); q[:m] = np.where(c >= 0, old[:m][:, c], np.nan); a = int(np.searchsorted(G["t"], pd.Timestamp(A))); q[a:] = np.nan; o = {}
    for f in floors: w = np.load(f"data/c1_{f}.npz", allow_pickle=True); s = {x: i for i, x in enumerate(w["syms"])}; e = np.array([s[x] for x in G["syms"]]); assert int(w["first"]) == int((G["t"][a] - TL.T0) // pd.Timedelta(hours=1)) - 1; p = q.copy(); k = min(len(p) - a, len(w["p"])); p[a:a + k] = w["p"][:k][:, e]; o[f] = p
    return X, o
def weights(X, p, floor, k): return np.nan_to_num(Y.trade(X, p, **{**Z41.FROZEN["set"], "target": .4 * k, "mg": 5 * k, "wide": .25 * k, "short": .05 * k, "least": floor, "top": 400 if floor >= 1e6 else 600})).astype(np.float32)
def strict(X, under): G = X["G"]; cb, cs = X["P"]["2 bps through"]; e = np.where(G["adv"] < under, EXTRA, 0.); return cb + e, cs + e      # the price 2 bps through the orders, and 10 bps more on every trade in the coins no test has seen
def _go(a):
    import rounds.b1 as B1
    n, f, floor, l, under = a; X, p = _X; G = X["G"]; W = weights(X, p[f], floor, LEVEL[l]); K = {**X["P"], "strict": strict(X, under)}; D = {}; S = {}; s = int(np.searchsorted(G["t"], pd.Timestamp(A))); w = W[s:]; U = Z1.universe(G, 400 if floor >= 1e6 else 600, floor)[s:].sum(1); yr = pd.DatetimeIndex(G["t"][s:]).year
    I = " | ".join(f"{y}: {U[yr == y].mean():.0f} coins to trade, held {(np.abs(w[yr == y]) > 1e-4).sum(1).mean():.0f}, gross {np.abs(w[yr == y]).sum(1).mean():.2f}, in coins under ${under / 1e6:g}M {(np.abs(w[yr == y]) * (G['adv'][s:][yr == y] < under)).sum(1).mean():.2f}" for y in (2025, 2026))
    for r, (cb, cs) in K.items():
        net, each, pos = Z41.held(G, W, cb, cs); D[r] = E2.day(G, net, A, B); S[r] = {g: pd.Series(np.where(m, each, 0.).sum(1), G["t"]).resample("D").sum()[A:B] for g, m in ((f"under ${under / 1e6:g}M", G["adv"] < under), (f"${under / 1e6:g}M to $1.5M", (G["adv"] >= under) & (G["adv"] < 1.5e6)), ("$1.5M to $5M", (G["adv"] >= 1.5e6) & (G["adv"] < 5e6)), ("over $5M", G["adv"] >= 5e6))}
        if r == "strict": q = L.run(G, W, cb, cs, .2, 1)[2]; tr = np.abs(q[s:]); S["traded"] = {y: (tr[yr == y].sum() / ((yr == y).sum() / 24), (tr[yr == y] * (G["adv"][s:][yr == y] < under)).sum() / max(tr[yr == y].sum(), 1e-9)) for y in (2025, 2026)}
        if l == "Max": D[r, 200] = (lambda h: (1 + h).resample("D").prod()[A:B] - 1)(B1.small({**X, "P": {"limit": (cb, cs)}}, W, 2., 200., A, B)[0])
    return n, l, D, S, I
def step(f):
    global _X; from multiprocessing import get_context
    t = time.time(); out = f"data/c2_test_{f}.pkl"; assert not os.path.exists(out), "the test has been run"; assert f == ".5" or os.path.exists("data/c2_passed_.5"), "step 1 comes first"; under = {".5": 1e6, ".3": 5e5}[f]; app = ("1", 1.5e6) if f == ".5" else (".5", 5e5); X, p = load((app[0], f)); _X = X, p; print("data", round(time.time() - t), "s", flush=True)
    with get_context("fork").Pool(4) as P: R = P.map(_go, [(n, g, w, l, under) for n, g, w in (("before", *app), ("new", f, float(f) * 1e6)) for l in LEVEL], chunksize=1)
    pd.to_pickle(R, out); report(R, under); print(round(time.time() - t), "s")
def line(x): return f"{T.month(x):+.1%} a month (2025 {T.month(x['2025']):+.1%}, 2026 {T.month(x['2026']):+.1%}, Jul-Nov {T.month(x['2026-07':]):+.1%}), Sharpe {x.mean() / x.std() * 365 ** .5:.2f}, worst fall {-T.fall(x):.0%}, worst day {x.min():.0%}"
def report(R, under):
    D = {(n, l): d for n, l, d, _, _ in R}; S = {(n, l): s for n, l, _, s, _ in R}
    for n, l, _, s, i in R: print(f"{n} {l}: {i} | traded " + ", ".join(f"{y}: {a:.1f} times a day, {b:.0%} of it in those coins" for y, (a, b) in s["traded"].items()))
    for k, q in (("Normal", 0), ("Max", 0), ("Max", 200)):
        for r in ("limit", "2 bps through", "strict"):
            c = (r, q) if q else r; a, b = (D[n, k][c][A:LAST] for n in ("before", "new")); g = T.luck(b, a); print(f"{k}{f' ${q}' if q else ''}, {r}\n   before: {line(a)}\n   new:    {line(b)}\n   new at the worst fall of before {T.at(b, T.fall(a)):+.1%}; gain in Sharpe {g[0]:+.2f}, luck p {g[1]:.3f}; more in {np.mean([(1 + b[m]).prod() > (1 + a[m]).prod() for m in sorted(set(b.index.strftime('%Y-%m')))]):.0%} of the months; 1 to 21 December {(1 + D['before', k][c]['2026-12-01':]).prod() - 1:+.1%}, new {(1 + D['new', k][c]['2026-12-01':]).prod() - 1:+.1%}", flush=True)
    for r in ("limit", "2 bps through", "strict"): print(r, "Normal, by coin size:", " | ".join(f"{g}: {x[A:LAST].mean():+.3%} a day, Sharpe {x[A:LAST].mean() / x[A:LAST].std() * 365 ** .5:.2f}, luck p {Z41.alone(x[A:LAST]):.4f} (2025 {x['2025'].mean():+.3%}, 2026 {x['2026-01':LAST].mean():+.3%})" for g, x in S["new", "Normal"][r].items()))
    for n in ("before", "new"):
        for k, c in (("Normal", "limit"), ("Max", ("limit", 200))): M = ((1 + D[n, k][c]).groupby(D[n, k][c].index.strftime("%Y-%m")).prod() - 1) * 100; print(n, k, c, *[f"\n   {y}: " + " ".join(f"{v:+.0f}" for v in M[M.index.str[:4] == str(y)]) for y in (2025, 2026)])
    x = S["new", "Normal"]["strict"][f"under ${under / 1e6:g}M"][A:LAST]; one = x.mean() > 0 and Z41.alone(x) <= .05; two = [T.at(b, T.fall(a)) > T.month(a) for a, b in ((D["before", k][c][A:LAST], D["new", k][c][A:LAST]) for k, c in (("Normal", "strict"), ("Max", ("strict", 200))))]; three = T.fall(D["new", "Max"]["strict", 200][A:LAST]) - T.fall(D["before", "Max"]["strict", 200][A:LAST]); four = T.month(D["new", "Normal"]["strict"]["2025"]) - T.month(D["before", "Normal"]["strict"]["2025"])
    print(f"1 those coins earn on their own: {one} | 2 more at the same worst fall, Normal and $200 at Max: {two} | 3 $200 at Max falls {three:+.1%} deeper: {three <= .05} | 4 2025 at Normal {four:+.1%} a month: {four >= -.03} | PASSED: {bool(one and all(two) and three <= .05 and four >= -.03)}")
if __name__ == "__main__": make() if ARGS[0] == "make" else step(ARGS[1])
