# twenty-fourth search (PROTOCOL24.md): the big coins. Own learners for big and small coins, the biggest without a forecast or not at all, and a trust by size that follows how right each group's forecasts were lately; 2022, 2023 and 2024 with the app's kind of models (those of each January, learning as they go), its optimiser at Max, orders of the full hour.
# usage: UNI=all DATA=data/new END=2026-12-22 l1.py run PART NAME,... (1: 2022 and 2023, 2: 2024; keeps the days in OUT) | l1.py show | l1.py trust (the factors by quarter) | l1.py later (the same in 2025 and 2026)
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.a14 as A14, rounds.a22 as A22, rounds.a3 as A3, rounds.g4 as G4, rounds.z41 as Z41, rounds.w21 as T, limits as L, engine2 as E2; from multiprocessing import get_context
OUT = os.environ.get("L1_OUT", "/dev/shm/l1"); YEARS = {1: (2022, 2023), 2: (2024,)}; BIG, BIGGEST = 1e7, 3e7; HALF, WAIT, LEAST = 60, 12, 90      # days, hours, days
SET = {**Z41.FROZEN["set"], "target": .8, "eta": .02, "mg": 10., "wide": .5, "short": .1, "kap": 1.1}      # Max as the app has it since 0.30.0
OLD = dict(trees="0:4", nets="0", jump="0:4"); OWN = lambda who: dict(trees=f"cn1e-5:4@{who}", nets=f"cau1e-4@{who}", jump="0:4")
VARIANTS = ("app", "own learners", "big as in January", "biggest: no forecast", "biggest: none held", "trust by size"); PLACEBOS = tuple(f"placebo {i}" for i in range(10)); COSTS = ("limit", "2 bps through")
A14.piece = lambda k, q, name, yr, way: (lambda z: (z["at"], z["p"]))(np.load(f"{OUT if '@' in way else Z.D + '/a13'}/{q}_{name}_{yr}_{way}.npz"))
def sums(X, p, big):      # by hour and group (big, small): forecast x outcome, forecast^2; both against their group, the outcome of the next 12 hours in units of the coin's volatility
    G = X["G"]; pf = G["pf"].astype(float); y = np.full(pf.shape, np.nan); y[:-WAIT] = pf[WAIT:] / pf[:-WAIT] - 1; y = np.clip(y / (G["vol"] * (WAIT / 24) ** .5), -4, 4); o = np.zeros((len(pf), 2, 2)); ok = np.isfinite(p) & np.isfinite(y) & G["U"]
    for g, m in enumerate((big, ~big)):
        k = ok & m; n = np.maximum(k.sum(1), 1)[:, None]; a = np.where(k, p, 0.); a = np.where(k, a - a.sum(1)[:, None] / n, 0.); b = np.where(k, y, 0.); b = np.where(k, b - b.sum(1)[:, None] / n, 0.); o[:, g, 0], o[:, g, 1] = (a * b).sum(1), (a * a).sum(1)
    return o
def trust(S):      # S: sums of consecutive hours -> the factor of each group in each hour, from outcomes known by then only
    n = len(S); K = np.zeros_like(S); K[WAIT + 1:] = S[: n - WAIT - 1]; al = 1 - .5 ** (1 / (HALF * 24)); E = pd.DataFrame(K.reshape(n, 4)).ewm(alpha=al, adjust=False).mean().values.reshape(n, 2, 2); C = np.cumsum(K.sum(1), 0); base = C[:, 0] / np.maximum(C[:, 1], 1e-12); slope = E[:, :, 0] / np.maximum(E[:, :, 1], 1e-12)
    f = np.clip(slope / np.maximum(base, 1e-12)[:, None], 0., 1.); f[: LEAST * 24 + WAIT + 1] = 1.; return f, slope, base
def groups(X, name):      # which coins are big; the placebo deals the same number of places by a fixed number drawn for each coin
    G = X["G"]; big = np.nan_to_num(G["adv"]) >= BIG
    if not name.startswith("placebo"): return big
    seed = int(name.split()[1]); u = np.array([np.random.default_rng([seed, *s.encode()]).random() for s in G["syms"]]); n = (big & G["U"]).sum(1); v = np.where(G["U"], u, -1.); r = np.argsort(np.argsort(-v, 1), 1); return r < n[:, None]
def base(X, k): fresh = np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float); return G4.learning(X, fresh, YEARS[k], A22.APP), fresh
def factors(name, k):      # the sums run on from stretch to stretch
    S = []; T_ = []
    for j in range(1, k + 1):
        X = Z.load(j); p, _ = base(X, j); t = pd.DatetimeIndex(X["G"]["t"]); m = (t >= X["A"]) & (t < X["B"]); S.append(sums(X, p, groups(X, name))[m]); T_.append(t[m])
    f, slope, b = trust(np.concatenate(S)); return pd.DatetimeIndex(np.concatenate(T_)), f, slope, b
def book(X, k, name):
    G = X["G"]; p, fresh = base(X, k); big = np.nan_to_num(G["adv"]) >= BIG; top = np.nan_to_num(G["adv"]) >= BIGGEST; free = None
    if name == "own learners": p = np.where(big, G4.learning(X, fresh, YEARS[k], OWN("big")), G4.learning(X, fresh, YEARS[k], OWN("small")))
    if name == "big as in January": p = np.where(big, G4.learning(X, fresh, YEARS[k], OLD), p)
    if name.startswith("biggest"): p = np.where(top, np.nan, p); X = {**X, "bk": np.where(top, 0., X["bk"])} if "none" in name else X; free = top if "none" not in name else None
    if name.startswith(("trust", "placebo")): t, f, _, _ = factors(name, k); g = np.ones((G["n"], 2)); at = t.get_indexer(pd.DatetimeIndex(G["t"])); g[at >= 0] = f[at[at >= 0]]; p = p * np.where(groups(X, name), g[:, :1], g[:, 1:])
    kw = {a: b for a, b in SET.items() if a != "eta"}; d = A3.ready(X, p, **kw)
    if free is not None: d["ok"] = d["ok"] | (free & G["U"] & np.isfinite(G["pf"]) & np.isfinite(G["vol"]))      # no forecast of its own, but there to balance the others
    return A3.joint(**d, eta=SET["eta"], top=2.)[0].astype(float)
def one(j):
    k, name = j; t0 = time.time(); X = _X; W = np.nan_to_num(book(X, k, name)); G = X["G"]; o = {c: E2.day(G, L.run(G, W, *X["P"][c], .2, 1)[0], X["A"], X["B"]) for c in COSTS}; pd.to_pickle(o, f"{OUT}/day_{k}_{name.replace(' ', '_')}.pkl"); a, b = (int(np.searchsorted(G["t"], pd.Timestamp(X[z]))) for z in "AB"); top = np.nan_to_num(G["adv"]) >= BIGGEST; print(k, name, "| holds", round(float(np.abs(W[a:b]).sum(1).mean()), 2), "in the biggest", round(float(np.abs(np.where(top, W, 0.)[a:b]).sum(1).mean()), 2), round(time.time() - t0), "s", flush=True)
month = lambda d: np.expm1(np.log1p(d).mean() * 30.4375); sharpe = lambda d: d.mean() / d.std() * 365 ** .5; fall = lambda d: (lambda c: float((1 - c / c.cummax()).max()))((1 + d).cumprod())
def days(name): return {c: pd.concat([pd.read_pickle(f"{OUT}/day_{k}_{name.replace(' ', '_')}.pkl")[c][str(YEARS[k][0]):str(YEARS[k][-1])] for k in YEARS]) for c in COSTS}
def show():
    app = days("app")
    for n in VARIANTS + PLACEBOS:
        try: d = days(n)
        except FileNotFoundError: print(n, "is missing"); continue
        for c in COSTS:
            s = f"{n:22s} {c:14s}"
            for y in ("2022", "2023", "2024"): a, b = d[c][y], app[c][y]; s += f" | {y} {month(a):+6.1%} ({(month(a) - month(b)) * 100:+5.1f}) {sharpe(a):5.2f} ({sharpe(a) - sharpe(b):+.2f}) {fall(a):4.0%}"
            u, q = T.luck(d[c], app[c]) if n != "app" else (0., 1.); print(s + f" | all {month(d[c]):+6.1%} {sharpe(d[c]):5.2f}, luck {q:.2f}", flush=True)
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "run":
        k = int(ARGS[1]); _X = Z.load(k); J = [(k, n) for n in ARGS[2].split(",")]
        with get_context("fork").Pool(int(os.environ.get("PROCS", 2))) as Q: list(Q.imap_unordered(one, J))
        print("all", round(time.time() - t0), "s")
    if ARGS[0] == "show": show()
    if ARGS[0] == "later":      # after the decision: what the factors would have been in 2025 and 2026 (forecasts only, nothing is traded)
        import rounds.a19 as A19; S, t = [], []
        for j in (1, 2, 3):
            X = Z.load(j); p = base(X, j)[0] if j < 3 else A19.forecast(X, A19.AGES[1], A22.APP, False, Z.forecast(X, Z41.FROZEN["mix"])); T_ = pd.DatetimeIndex(X["G"]["t"]); m = (T_ >= X["A"]) & (T_ < X["B"]); S.append(sums(X, p, groups(X, "trust by size"))[m]); t.append(T_[m])
        f, s, b = trust(np.concatenate(S)); d = pd.DataFrame({"factor of the big": f[:, 0], "factor of the small": f[:, 1], "slope big": s[:, 0], "slope small": s[:, 1], "slope of all": b}, pd.DatetimeIndex(np.concatenate(t)))["2025":]; print(d.resample("2MS").mean().round(2).T.to_string())
    if ARGS[0] == "trust":
        for n in ("trust by size", "placebo 0", "placebo 1"):
            t, f, s, b = factors(n, 2); d = pd.DataFrame({"big": f[:, 0], "small": f[:, 1], "slope big": s[:, 0], "slope small": s[:, 1], "slope of all": b}, t); print(n); print(d.resample("QS").mean().round(3).T.to_string())
