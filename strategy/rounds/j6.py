# twenty-second search: THE ONE TEST of PROTOCOL22.md, 2025-01..2026-11, December to the 21st beside it: the app 0.29.0 with a second stage that reads the schools in FROZEN too, at Max and Extreme, $5,000 and $200; fitted anew every January on all the past; the forecasts kept as wide as the app's hour by hour. Beside it the yardstick with the 87 readings the models have. Run once.
# usage: UNI=small DATA=data/new END=2026-12-22 j6.py rows | matrix (readings of the test years, nothing about what came of them) | j6.py fit END JOBS (END: 2025-01-01 or 2026-01-01; all fits of that January, JOBS at a time) | j6.py dry (2024 with the stages of rounds/j4.py fitted to the end of 2023, to check the script) | j6.py test
import os, sys, time; os.environ.setdefault("UNI", "small"); os.environ.setdefault("DATA", "data/new"); os.environ.setdefault("END", "2026-12-22"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.b1 as B1, rounds.a3 as A3, rounds.d1 as D1, rounds.g2 as G2, rounds.z41 as Z41, rounds.j4 as J4, engine2 as E2; from multiprocessing import get_context
FROZEN = dict(name="SMC", fits=(("raw", 1), ("raw", 2), ("place", 1), ("place", 2)), weight=.5)
CAPS = dict(mg=10., wide=.5, short=.1); LEVEL = {"Max": dict(target=.8, eta=.02, **CAPS), "Extreme": dict(target=1.2, eta=.02, **CAPS)}; COSTS = ("limit", "2 bps through"); OUT = f"{G2.Z.D}/j6_test.pkl"; R = "/dev/shm/j1"; O = J4.O; STAGES = {"new": FROZEN["name"], "yardstick": "had"}
def rows():
    import rounds.z1 as Z1, rounds.j1 as J1
    X, p = B1.load(3); G = X["G"]; U = Z1.universe(G, 400, 1.5e6); np.savez(f"{G2.Z.D}/e1_3.npz", U=U, mix=p.astype(np.float32), vol=G["vol"].astype(np.float32), beta=G["beta"].astype(np.float32), r=(G["r"] - G["pay"]).astype(np.float32), pf=G["pf"].astype(np.float32), close=G["c"].astype(np.float32), fund=G["fund"].astype(np.float32), adv=G["adv"].astype(np.float32), t=pd.DatetimeIndex(G["t"]).values, syms=np.array(G["syms"]), btc=G["btc"], A="2025-01-01", B="2026-12-22"); J1.make(3)
def columns(): N = np.load(f"{O}_names.npz")["names"]; return N, J4.pick(FROZEN["name"], N)
def matrix():      # raw and by places, as rounds/j4.py data, for the test years; only what the frozen stage reads
    import rounds.i6 as I6, rounds.z33 as Z33
    z = np.load(f"{R}_3.npz", allow_pickle=True); N, c = columns(); X = Z33.load(3); e = np.load(f"{G2.Z.D}/e1_3.npz", allow_pickle=True); lo = X["lo"]; at = {s: i for i, s in enumerate(e["syms"])}; H = np.full((len(z["t"]), 87), np.nan, np.float32); key = z["t"].astype(np.int64) * 2000 + z["i"]; o = np.argsort(key); done = np.zeros(len(key), bool); assert list(z["names"]) + [f"had | {i}" for i in range(87)] + ["had | the forecasts"] == list(N)
    for h in range(4):
        _, r = Z33.rows(X, h); t = r["ti"] - lo; ok = (t >= 0) & (t % 4 == z["t"][0] % 4)
        if not ok.any(): continue
        k = np.array([at.get(s, -1) for s in r["syms"]])[r["ci"]]; ok &= k >= 0; j = np.where(ok)[0]; k = t[j].astype(np.int64) * 2000 + k[j]; s = np.searchsorted(key[o], k); s[s >= len(key)] = 0; m = key[o][s] == k; F = np.load(f"{G2.Z.D}/s2a{'h' + str(h) if h else ''}_{X['end']}_X.npy", mmap_mode="r"); w = o[s[m]]; b = np.argsort(j[m]); H[w[b]] = F[j[m][b]]; done[w] = True
    n = len(z["names"]); A = np.load(f"{R}_3_F.npy", mmap_mode="r"); F = np.empty((len(key), len(c)), np.float32)
    for a, x in enumerate(c): F[:, a] = A[:, x] if x < n else H[:, x - n] if x < n + 87 else z["mix"]
    hr = pd.factorize(z["time"])[0]; b = np.flatnonzero(np.r_[True, hr[1:] != hr[:-1], True]); np.save(f"{O}t_raw.npy", F); np.save(f"{O}t_place.npy", I6.places(F, b, np.load(f"{O}_names.npz")["same"][c])); print("rows with the 87 readings:", round(done.mean(), 4), F.shape)
def known(end):      # rows, targets and forecasts up to two days before END: those of 2021-07..2024-12 and, for 2026, those of 2025
    z = J4.I2.rows(); Z = [z] + ([dict(np.load(f"{R}_3.npz", allow_pickle=True))] if end > "2025-01-01" else []); n, y, m = [], [], []
    for w in Z: k = w["time"] < np.datetime64(end) - np.timedelta64(48, "h"); q = int(k.sum()); assert k[:q].all(); n.append(q); y.append(.5 * (np.nan_to_num(w["y12"][:q]) + np.nan_to_num(w["y24"][:q])).astype(np.float64)); m.append(w["mix"][:q].astype(np.float64))
    y, m = np.concatenate(y), np.concatenate(m); return n, y, m, (y * m).sum() / (m * m).sum()
def fit(j):
    import lightgbm as lgb
    who, kind, seed, end, thr = j; n, y, m, g = known(end); N, c = columns(); k = J4.pick(STAGES[who], N); at = {x: i for i, x in enumerate(c)}; A = np.load(f"{O}_{kind}.npy", mmap_mode="r"); B = np.load(f"{O}t_{kind}.npy", mmap_mode="r"); X = np.empty((sum(n), len(k)), np.float32)
    for a, x in enumerate(k):
        X[:n[0], a] = A[:n[0], x]
        if len(n) > 1: X[n[0]:, a] = B[:n[1], at[x]]
    M = lgb.train({**J4.PAR, "seed": seed, "num_threads": thr}, lgb.Dataset(X, (y - g * m).astype(np.float32), free_raw_data=True), 200); del X; F = np.column_stack([B[:, at[x]] for x in k]); np.save(f"{O}_out_{end}_{who}_{kind}_{seed}.npy", M.predict(F, num_threads=thr)); M.save_model(f"{G2.Z.D}/j6_{end}_{who}_{kind}_{seed}.txt"); return who, kind, seed, end, n, round(g, 5)
def extra(shape, dry, who):      # what the second stage says, in the units of the forecasts; each year from the fit of its January
    w = np.load(f"{R}_{2 if dry else 3}.npz", allow_pickle=True)
    if dry: s = J4.stage(STAGES[who], O + "y")[0][-len(w["t"]):] / known("2024-01-01")[3]
    else:
        yr = pd.DatetimeIndex(w["time"]).year.values; s = np.full(len(yr), np.nan)
        for y in (2025, 2026): end = f"{y}-01-01"; k = yr == y; s[k] = np.mean([np.load(f"{O}_out_{end}_{who}_{a}_{b}.npy") for a, b in FROZEN["fits"]], 0)[k] / known(end)[3]
    o = np.full(shape, np.nan); o[w["t"], w["i"]] = s; return np.nan_to_num(pd.DataFrame(o).ffill(limit=3).values)
def width(G, p): m, U, v = E2.neutral(G, p * G["vol"]); return np.sqrt((np.where(U, m / v, 0.) ** 2).sum(1) / np.maximum(U.sum(1), 1))
def book(j):
    l, n = j; G = _X["G"]; p = _p
    if n != "app": r = p + FROZEN["weight"] * _E[n]; p = r * np.nan_to_num(width(G, p) / np.maximum(width(G, r), 1e-12), nan=1.)[:, None]
    return j, np.nan_to_num(A3.trade(_X, p, **{**Z41.FROZEN["set"], **LEVEL[l]})).astype(np.float32)
def one(j): l, n, m, c = j; h, k, g = D1.small(_X, _W[l, n], 2., m, A, B, costs=c, **(dict(even=.5) if m <= 500 else {})); return j, D1.days(h), f"holds {g.mean():.2f}x, {k[1]:.0f} orders and {k[2]:.1f}x a day"
def line(d): u = d[:LAST]; return f"{D1.month(u):+.1%} a month (" + ", ".join(f"{n} {D1.month(u[a:b]):+.1%}" for n, a, b in PARTS) + f"), Sharpe {D1.sharpe(u):.2f}, worst fall {D1.fall(u):.0%}, worst day {u.min():.0%}"
def bymonth(d): m = d[:LAST].resample("MS").apply(lambda x: (1 + x).prod() - 1) * 100; return " / ".join(f"{y}: " + " ".join(f"{v:+.0f}" for v in m[m.index.year == y]) for y in sorted(set(m.index.year)))
if __name__ == "__main__":
    t0 = time.time(); assert FROZEN["name"], "nothing frozen"
    if ARGS[0] in ("rows", "matrix"): globals()[ARGS[0]](); print(round(time.time() - t0), "s"); sys.exit()
    if ARGS[0] == "fit":
        n = int(ARGS[2])
        with get_context("spawn").Pool(n) as P:
            for x in P.imap_unordered(fit, [(w, k, s, ARGS[1], max(4 // n, 1)) for w in STAGES for k, s in FROZEN["fits"]]): print(*x, round(time.time() - t0), "s", flush=True)
        sys.exit()
    dry = ARGS[0] == "dry"
    if dry: A, B, LAST, PARTS = "2024-01-01", "2025-01-01", "2024-12-31", (("first half", "2024-01", "2024-06"), ("second half", "2024-07", "2024-12")); _X = G2.Z.load(2); _p = np.load("/dev/shm/i7_2.npy").astype(float)
    else: assert ARGS[0] == "test" and not os.path.exists(OUT), "the test has been run"; A, B, LAST, PARTS = "2025-01-01", "2026-12-22", "2026-11-30", (("2025", "2025-01", "2025-12"), ("2026", "2026-01", "2026-11-30"), ("Jun-Nov 2026", "2026-06", "2026-11-30")); _X, _p = B1.load(3)
    _E = {n: extra(_p.shape, dry, n) for n in STAGES}; a0 = int(np.searchsorted(_X["G"]["t"], pd.Timestamp(A))); print("the second stage speaks for", {n: round(float((x[a0:] != 0).sum() / np.isfinite(_p[a0:]).sum()), 3) for n, x in _E.items()}, "of the forecasts", round(time.time() - t0), "s", flush=True); NAMES = ("app", *_E)
    with get_context("fork").Pool(3 if dry else 2) as Q: _W = dict(Q.imap_unordered(book, [(l, n) for l in LEVEL for n in NAMES]))
    print("books", round(time.time() - t0), "s", flush=True)
    with get_context("fork").Pool(3) as Q: S = {j: (d, s) for j, d, s in Q.imap_unordered(one, [(l, n, m, c) for m in (5000., 200.) for l in LEVEL for n in NAMES for c in COSTS])}
    dry or pd.to_pickle(dict(R=S), OUT); ok = []
    for m in (5000., 200.):
        for l in LEVEL:
            for c in COSTS:
                (a, x_), (b, y_) = S[l, "app", m, c], S[l, "new", m, c]; u, v = a[:LAST], b[:LAST]; luck = float(Z41.alone(np.log1p(v) - np.log1p(u))); g = {n: D1.month(v[i:k]) - D1.month(u[i:k]) for n, i, k in PARTS}; deep = D1.fall(u) - D1.fall(v); ds = D1.sharpe(v) - D1.sharpe(u); y, w_ = S[l, "yardstick", m, c]; y = y[:LAST]
                print(f"{l}, ${m:,.0f}, {c}\n   the app: {line(a)}; {x_}\n   the new: {line(b)}; {y_}\n   luck p {luck:.3f}, fall {deep * 100:+.1f} points, Sharpe {ds:+.2f} ({'%+.2f, p %.3f' % G2.T.luck(v, u)} at equal swings)" + ("" if dry else f" | 1 to 21 December: {(1 + a['2026-12':]).prod() - 1:+.1%} | {(1 + b['2026-12':]).prod() - 1:+.1%}") + f"\n   (the yardstick: {line(y)}; luck p {float(Z41.alone(np.log1p(y) - np.log1p(u))):.3f})", flush=True)
                if not dry: ok.append(bool(g["2026"] > 0 and g["Jun-Nov 2026"] > 0 and g["2025"] >= -.03 and deep <= (.03 if m > 500 else .05) and ds >= 0 and (luck <= .05 or m <= 500)))
    for l in LEVEL: print(f"{l}, $200, by month\n   the app {bymonth(S[l, 'app', 200., 'limit'][0])}\n   the new {bymonth(S[l, 'new', 200., 'limit'][0])}")
    dry or print("PASSED:", all(ok), ok); print(round(time.time() - t0), "s")
