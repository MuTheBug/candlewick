# twenty-third search (PROTOCOL23.md, item 1): the book decided a few minutes before the full hour, traded with orders that go out a minute after the cut. Prices, limit orders and costs from the minutes (as rounds/a6.py), forecasts from rounds/k1.py, volatility as known at the cut; correlations, turnover and the daily book as known at the full hour before.
# usage: UNI=all k2.py costs MARK:FIRST ...  (orders go out FIRST minutes after the mark; -> /dev/shm/k1/c_K_MARK_FIRST.npz) | k2.py show MARK:FIRST ...   (0:2 is the app)
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.k1 as K1, rounds.z33 as Z, rounds.a3 as A3, rounds.a6 as A6, rounds.g2 as G2, limits as L, engine2 as E2
FUND = os.environ.get("FUND", "right")      # the funding of the full hour that follows the cut: paid on what is held then ("right": an order that fills after it neither pays nor gets it), on all that was ordered ("new": so the numbers of 0.30.0 were made; CHECKS.md, second round) or on what was held before ("old")
OUT = "/dev/shm/k1"; COSTS = ("limit", "2 bps through")
def costs(k, mark, first):
    f = f"{OUT}/c_{k}_{mark}_{first}.npz"
    if not os.path.exists(f): pf, C = A6.make([mark], first=first, last=15, procs=4, stretches=(k,))[k]; np.savez(f, pf=pf[:, 0], cost=C[:, :, :, 0])
    return np.load(f)
def _late(a):      # a coin's month: are the orders that go out at the mark still open at the full hour? [rule, buying or selling, hour]
    s, i, m, mark, first = a; z = A6.A.minutes(s, m)
    if z is None: return None
    x, tick = z; c = pd.Series(x[:, 2]).ffill(limit=120).values.astype(float); t0, a0, b0 = _L; H = len(x) // 60; t = int((pd.Timestamp(m + "-01") - t0).total_seconds() // 3600) + np.arange(H); w = (t >= a0) & (t < b0); t, j = t[w], np.arange(H)[w] * 60
    if not len(t): return None
    p0 = np.r_[c, np.full(60, np.nan)][j + mark + first - 1]; ok = np.isfinite(p0); o = np.ones((len(COSTS), 2, len(t)), bool); pad = np.vstack([x, np.full((60, 3), np.nan, x.dtype)])
    if ok.any():
        W = np.stack([pad[b:b + first + 15] for b in j[ok] + mark]).astype(np.float32)
        for r, n in enumerate(COSTS):
            off, every, last, th = A6.RULES[n]
            for u, sd in enumerate((1., -1.)): _, lim, mins = L.fill(W, p0[ok], np.full(ok.sum(), tick), np.full(ok.sum(), sd), off, every, last, th, first); o[r, u, ok] = ~lim | (mark + first + mins - 1 >= 60)      # its minute is mark + first + mins - 1
    return i, t, o
def late(k, mark, first):      # -> [rule, side, hour, coin]: filled only after the full hour (or not known)
    global _L; f = f"{OUT}/late_{k}_{mark}_{first}.npy"
    if os.path.exists(f): return np.load(f, mmap_mode="r")
    from multiprocessing import get_context
    X = Z._X.get(k) or Z.load(k); G = X["G"]; n = G["n"]; _L = (pd.Timestamp(G["t"][0]), int(np.searchsorted(G["t"], pd.Timestamp(X["A"]))), min(int(np.searchsorted(G["t"], pd.Timestamp(X["B"]))), n)); o = np.ones((len(COSTS), 2, n, len(G["syms"])), bool); J = [(s, i, str(m), mark, first) for m in pd.period_range(X["A"], pd.Timestamp(X["B"]) - pd.Timedelta(days=1), freq="M") for i, s in enumerate(G["syms"])]
    with get_context("fork").Pool(3) as Q:
        for r in Q.imap_unordered(_late, J, chunksize=20):
            if r is not None: i, t, x = r; o[:, :, t, i] = x
    np.save(f, o); return o
KW = {k: float(v) for k, v in (q.split("=") for q in os.environ.get("KW", "").split(",") if q)}; TAG = "".join(f"_{k}{v:g}" for k, v in KW.items())      # other settings of the optimiser, such as kap=1.1
KIND = os.environ.get("KIND", "monthly")      # monthly: models fitted anew every month; app: those of each January, learning as they go (2022, 2023, 2024: rounds/i7.py, k7.py), months without them as monthly
def whole(k): return (np.load(f"/dev/shm/i7_{k}.npy") if KIND == "app" else np.load(f"{Z.D}/a1_{k}.npz")["p"]).astype(float)
PRES = {"monthly": "", "app": "L", "every": "E", "all": "N", "other": "F"}; PRE = PRES.get(KIND)      # every: as app, with trees that learned from the rows of every hour; all: networks and jumps too
SETS = {"both": ("every", "all"), "two": ("other", "all")}      # both: new trees, half of the networks (and jumps) as they are and half new; two: the same with trees from other seeds in the first half: twice as many models
def width(G, p): m, U, v = E2.neutral(G, p * G["vol"]); return np.sqrt((np.where(U, m / v, 0.) ** 2).sum(1) / np.maximum(U.sum(1), 1))
def said(X, mark):      # the forecasts of KIND; new ones kept as wide as the app's, hour by hour
    if KIND in ("monthly", "app"): return ahead(X, mark, PRE)
    r = np.mean([ahead(X, mark, PRES[k]) for k in SETS.get(KIND, (KIND,))], 0); p = ahead(X, mark, "L"); return r * np.nan_to_num(width(X["G"], p) / np.maximum(width(X["G"], r), 1e-12), nan=1.)[:, None]
def ahead(X, mark, PRE):      # the forecasts of rounds/k1.py for a full hour, made 60 - mark minutes before it: they stand in the row of the full hour before
    G = X["G"]; o = np.full((G["n"], len(G["syms"])), np.nan, np.float32); at = {s: i for i, s in enumerate(G["syms"])}
    for m in pd.period_range(X["A"], pd.Timestamp(X["B"]) - pd.Timedelta(days=1), freq="M"):
        f = f"{OUT}/{PRE if m.year > 2021 else ''}{X['end']}_{mark:02d}_{m}.npz"
        if not os.path.exists(f): print("missing", f); continue
        z = np.load(f, allow_pickle=True); j = np.array([at.get(s, -1) for s in z["syms"]]); r = int(z["first"]) - X["lo"] - 1 + np.arange(len(z["p"])); w = (r >= 0) & (r < G["n"]); o[np.ix_(r[w], j[j >= 0])] = z["p"][w][:, j >= 0]
    return o.astype(float)
def early(X, mark):      # each coin's volatility as it is known at the mark: from closes that are 60 - mark minutes older; in the row of the full hour before
    G = X["G"]; S = {s: i for i, s in enumerate(np.load(f"{OUT}/syms.npy"))}; P = np.load(f"{OUT}/p_{mark}.npy", mmap_mode="r")[0]; q = int((K1.TL.T0 + pd.Timedelta(hours=X["lo"]) - K1.FROM).total_seconds() // 3600) - 1 + np.arange(G["n"]); w = (q >= 0) & (q < len(P)); j = np.array([S.get(s, -1) for s in G["syms"]]); c = np.vstack([G["c"][:1], G["c"][:-1]]).astype(float); x = np.asarray(P[q[w]])[:, j]; y = c[w]; k = np.isfinite(x) & (j >= 0); y[k] = x[k]; c[w] = y
    def vol(c): lc = np.log(c[3::4]); r = np.diff(lc, axis=0, prepend=np.nan); r = np.where(G["live"][3::4][:len(r)], r, np.nan); return np.sqrt(pd.DataFrame(r ** 2).ewm(halflife=120, min_periods=42).mean().values)
    g = np.repeat(np.nan_to_num(vol(c) / vol(G["c"].astype(float)), nan=1., posinf=1.), 4, 0); g = np.vstack([np.ones((3, g.shape[1])), g])[:G["n"]]; g = np.vstack([g, np.ones((max(G["n"] - len(g), 0), g.shape[1]))]); v = G["vol"] * np.clip(g, .5, 2.); return np.vstack([v[1:], v[-1:]])
def moved(X, k, mark, first):      # the stretch with decisions at the mark: returns from there to there (two minutes after it), costs against that price
    if mark == 0 and first == 2: return X
    G = X["G"]; z = costs(k, mark, first); pf = np.where(np.isfinite(z["pf"]), z["pf"], G["pf"]).astype(float); r = np.zeros_like(G["r"]); r[:-1] = pf[1:] / pf[:-1] - 1; back = G["pf"][1:] / G["pf"][:-1] - 1; whole = np.isfinite(r[:-1]) & np.isfinite(back); r[:-1] = np.where(whole, r[:-1], G["r"][:-1]); r[-1] = G["r"][-1]
    P = {n: tuple(np.where(np.isfinite(z["cost"][i, u]), z["cost"][i, u], X["P"][n][u]).astype(np.float64) for u in (0, 1)) for i, n in enumerate(COSTS)}
    if FUND == "right" and mark: q = late(k, mark, first); P = {n: (P[n][0] - G["pay"] * q[i, 0], P[n][1] + G["pay"] * q[i, 1]) for i, n in enumerate(COSTS)}      # "pay" is taken from the whole new position: what was bought too late gets it back, what was sold too late pays it
    return {**X, "P": P, "G": {**G, "r": np.nan_to_num(r), "pf": np.where(np.isfinite(G["pf"]), pf, np.nan), "t": pd.DatetimeIndex(G["t"]) + pd.Timedelta(minutes=mark), "vol": early(X, mark) if mark else G["vol"], "pay": G["pay"] if FUND != "old" or not mark else np.vstack([G["pay"][1:], G["pay"][-1:]])}}
def one(j):      # the results are kept, so that a run can go on where it stopped
    k, mark, first = j; f = f"{OUT}/o_{k}_{mark}_{first}_{os.environ.get('LEVEL', 'Max')}{'' if FUND == 'new' or not mark else '_' + FUND}{'' if KIND == 'monthly' else '_' + KIND}{TAG}.pkl"
    if os.path.exists(f): return j, pd.read_pickle(f)
    X = moved(_X[k], k, mark, first); p = whole(k) if mark == 0 else said(X, mark); W = np.nan_to_num(A3.trade(X, p, **{**G2.SET, **G2.MAX, **KW})); del p; o = {}; a, b = (int(np.searchsorted(X["G"]["t"], pd.Timestamp(X[q]))) for q in "AB")
    for c in COSTS: net, _, tr = L.run(X["G"], W, *X["P"][c], .2, 1); q = tr[a:b]; cb, cs = (x[a:b] for x in X["P"][c]); o[c] = E2.day(X["G"], net, X["A"], X["B"]), float(np.where(q > 0, q * cb, -q * cs).sum() / np.abs(q).sum() * 1e4), float(np.abs(q).sum() / (b - a) * 24); c == "limit" and FUND != "old" and KIND == "monthly" and not TAG and np.savez(f"{OUT}/w_{k}_{mark}_{first}.npz", Q=tr.astype(np.float32))
    pd.to_pickle(o, f); return j, o
if __name__ == "__main__":
    t0 = time.time(); V = [tuple(int(x) for x in a.split(":")) for a in ARGS[1:]]
    if ARGS[0] == "costs":
        for k in (1, 2):
            Z._X[k] = Z.load(k)
            for m, f in V: costs(k, m, f); print("stretch", k, "mark", m, "first", f, round(time.time() - t0), "s", flush=True)
            del Z._X[k]
        sys.exit()
    from multiprocessing import get_context
    _X, O = {}, {}; KS = [int(x) for x in os.environ.get("ONLY", "12")]      # which stretches
    for k in KS:
        _X = {k: Z.load(k)}
        with get_context("fork").Pool(int(os.environ.get("PROCS", "2")), maxtasksperchild=1) as Q: O.update(Q.imap_unordered(one, [(k, *v) for v in V]))
    print("Max; 2021-07..2023-12 | 2024: a month, Sharpe, worst fall; what a trade costs against the price two minutes after the mark, bps; traded a day; gain in Sharpe at equal swings against the first (luck p)")
    for c in COSTS:
        print(c)
        for v in V: R = [O[(k, *v)][c] for k in KS]; B = [O[(k, *V[0])][c] for k in KS]; n = lambda d: d.set_axis(d.index.normalize()); print(f"   cut {60 - v[0] if v[0] else 0} min before, orders {'%d min before' % (60 - v[0] - v[1]) if v[0] and v[0] + v[1] < 60 else '%d min after' % ((v[0] + v[1]) % 60)}: " + " | ".join(f"{G2.month(d):+.1%} {d.mean() / d.std() * 365 ** .5:.2f} {-G2.T.fall(d):.0%}, {q:.2f} bps, {u:.1f}x" for d, q, u in R) + ("" if v == V[0] else " || " + " | ".join("%+.2f (%.3f)" % G2.T.luck(n(x[0]).iloc[:min(len(x[0]), len(y[0]))], n(y[0]).iloc[:min(len(x[0]), len(y[0]))]) for x, y in zip(R, B))), flush=True)
    print(round(time.time() - t0), "s")
