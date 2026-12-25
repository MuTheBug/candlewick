# twenty-first search: THE ONE TEST of PROTOCOL21.md, 2025-01..2026-11, December to the 21st beside it: the app 0.29.0 with a second stage that reads the classic indicators and Wyckoff's readings too, at Max and Extreme, $5,000 and $200. The second stage is fitted anew every January on all the past. Beside it: fitted once in January 2025, and the yardstick with the 87 readings the models have. Run once.
# usage: UNI=small DATA=data/new END=2026-12-22 i8.py rows | matrix (readings of the test years, nothing about what came of them) | i8.py fit NAME KIND SEED END (NAME: app or had; END: 2025-01-01, 2026-01-01, or 2024-01-01 for the dry run) | i8.py dry (2024 with stages fitted to the end of 2023, to check the script) | i8.py test
import os, sys, time; os.environ.setdefault("UNI", "small"); os.environ.setdefault("DATA", "data/new"); os.environ.setdefault("END", "2026-12-22"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.b1 as B1, rounds.a3 as A3, rounds.d1 as D1, rounds.g2 as G2, rounds.z41 as Z41; from multiprocessing import get_context
FROZEN = dict(stages=(("raw", 1), ("raw", 2), ("place", 1), ("place", 2)), weight=.5)
CAPS = dict(mg=10., wide=.5, short=.1); LEVEL = {"Max": dict(target=.8, eta=.02, **CAPS), "Extreme": dict(target=1.2, eta=.02, **CAPS)}; COSTS = ("limit", "2 bps through"); OUT = f"{G2.Z.D}/i8_test.pkl"; R = "/dev/shm/i1"; S = "/dev/shm/i6"
def rows():
    import rounds.z1 as Z1, rounds.i1 as I1
    X, p = B1.load(3); G = X["G"]; U = Z1.universe(G, 400, 1.5e6); np.savez(f"{G2.Z.D}/e1_3.npz", U=U, mix=p.astype(np.float32), vol=G["vol"].astype(np.float32), beta=G["beta"].astype(np.float32), r=(G["r"] - G["pay"]).astype(np.float32), pf=G["pf"].astype(np.float32), close=G["c"].astype(np.float32), fund=G["fund"].astype(np.float32), adv=G["adv"].astype(np.float32), t=pd.DatetimeIndex(G["t"]).values, syms=np.array(G["syms"]), btc=G["btc"], A="2025-01-01", B="2026-12-22"); I1.make(3)
def matrix():      # raw and by places, as rounds/i6.py data, for the test years
    import rounds.i6 as I6, rounds.z33 as Z33
    z = np.load(f"{R}_3.npz", allow_pickle=True); N = list(z["names"]) + [f"had {i}" for i in range(87)] + ["the forecasts"]; X = Z33.load(3); e = np.load(f"{G2.Z.D}/e1_3.npz", allow_pickle=True); lo = X["lo"]; at = {s: i for i, s in enumerate(e["syms"])}; O = np.full((len(z["t"]), 87), np.nan, np.float32); key = z["t"].astype(np.int64) * 2000 + z["i"]; o = np.argsort(key); done = np.zeros(len(key), bool)
    for h in range(4):
        _, r = Z33.rows(X, h); t = r["ti"] - lo; ok = (t >= 0) & (t % 4 == z["t"][0] % 4)
        if not ok.any(): continue
        c = np.array([at.get(s, -1) for s in r["syms"]])[r["ci"]]; ok &= c >= 0; j = np.where(ok)[0]; k = t[j].astype(np.int64) * 2000 + c[j]; s = np.searchsorted(key[o], k); s[s >= len(key)] = 0; m = key[o][s] == k; F = np.load(f"{G2.Z.D}/s2a{'h' + str(h) if h else ''}_{X['end']}_X.npy", mmap_mode="r"); w = o[s[m]]; b = np.argsort(j[m]); O[w[b]] = F[j[m][b]]; done[w] = True
    print("rows with the 87 readings:", round(done.mean(), 4)); F = np.column_stack([np.load(f"{R}_3_F.npy"), O, z["mix"][:, None]]); keep = np.array(["net buying" not in n for n in N]); F, N = F[:, keep], [n for n, k in zip(N, keep) if k]; assert N == list(np.load(f"{S}_names.npz")["names"]); same = np.load(f"{S}_names.npz")["same"]; hr = pd.factorize(z["time"])[0]; b = np.flatnonzero(np.r_[True, hr[1:] != hr[:-1], True]); np.save(f"{S}t_raw.npy", F); np.save(f"{S}t_place.npy", I6.places(F, b, same)); print(F.shape)
def rows_known(end):      # rows, targets and forecasts up to two days before END: those of 2021-07..2024-12 and, from 2025 on, those of the test years that lie before it
    import rounds.i2 as I2
    z = I2.rows(); T = z["time"]; y, m = [.5 * (np.nan_to_num(z["y12"]) + np.nan_to_num(z["y24"])).astype(np.float64)], [z["mix"].astype(np.float64)]; k = [T < np.datetime64(end) - np.timedelta64(48, "h")]
    if end > "2025-01-01": w = np.load(f"{R}_3.npz", allow_pickle=True); k.append(w["time"] < np.datetime64(end) - np.timedelta64(48, "h")); y.append(.5 * (np.nan_to_num(w["y12"]) + np.nan_to_num(w["y24"])).astype(np.float64)); m.append(w["mix"].astype(np.float64))
    n = [int(x.sum()) for x in k]; assert all(x[:q].all() for x, q in zip(k, n)); y, m = (np.concatenate([x[:q] for x, q in zip(v, n)]) for v in (y, m)); return n, y, m, (y * m).sum() / (m * m).sum()
def fit(name, kind, seed, end):      # as rounds/i6.py and i9.py
    import lightgbm as lgb, rounds.i6 as I6
    n, y, m, g = rows_known(end); N = list(np.load(f"{S}_names.npz")["names"]); c = I6.pick(name, N); F = [np.load(f"{S}_{kind}.npy", mmap_mode="r"), np.load(f"{S}t_{kind}.npy", mmap_mode="r") if end >= "2025-01-01" else None]; sel = lambda A, a, b: np.asarray(A[a:b]) if len(c) == A.shape[1] else np.asarray(A[a:b])[:, c]
    X = np.concatenate([sel(A, 0, q) for A, q in zip(F, n)]) if len(n) > 1 else sel(F[0], 0, n[0]); B = lgb.train(dict(objective="l2", learning_rate=.03, num_leaves=31, min_data_in_leaf=3000, feature_fraction=.3, bagging_fraction=.3, bagging_freq=1, lambda_l2=50., max_bin=63, num_threads=4, verbose=-1, seed=seed), lgb.Dataset(X, (y - g * m).astype(np.float32), free_raw_data=True), 200); del X
    if end < "2025-01-01": import rounds.i2 as I2; a = int(np.searchsorted(I2.rows()["time"], np.datetime64(end))); Q = sel(F[0], a, None)
    else: Q = sel(F[1], 0, None)
    np.save(f"{S}_out_{end}_{name}_{kind}_{seed}.npy", B.predict(Q, num_threads=4)); B.save_model(f"{G2.Z.D}/i8_{end}_{name}_{kind}_{seed}.txt"); print(name, kind, seed, end, n, "rows; scale", round(g, 5), "->", len(Q), "missing", round(float(np.isnan(Q[::50]).mean()), 4), flush=True)
def extra(shape, dry, name="app", once=False):      # what the second stage says, in the units of the forecasts; each year from the fit of its January
    w = np.load(f"{R}_{2 if dry else 3}.npz", allow_pickle=True); yr = pd.DatetimeIndex(w["time"]).year.values; s = np.full(len(yr), np.nan)
    for y in ((2024,) if dry else (2025, 2026)): end = "2025-01-01" if once else f"{y}-01-01"; k = yr == y; s[k] = np.mean([np.load(f"{S}_out_{end}_{name}_{a}_{b}.npy") for a, b in FROZEN["stages"]], 0)[k] / rows_known(end)[3]
    o = np.full(shape, np.nan); o[w["t"], w["i"]] = s; return np.nan_to_num(pd.DataFrame(o).ffill(limit=3).values)
def one(j): l, n, m, c = j; h, k, g = D1.small(_X, _W[l, n], 2., m, A, B, costs=c, **(dict(even=.5) if m <= 500 else {})); return j, D1.days(h), f"holds {g.mean():.2f}x, {k[1]:.0f} orders and {k[2]:.1f}x a day"
def line(d): u = d[:LAST]; return f"{D1.month(u):+.1%} a month (" + ", ".join(f"{n} {D1.month(u[a:b]):+.1%}" for n, a, b in PARTS) + f"), Sharpe {D1.sharpe(u):.2f}, worst fall {D1.fall(u):.0%}, worst day {u.min():.0%}"
def bymonth(d): m = d[:LAST].resample("MS").apply(lambda x: (1 + x).prod() - 1) * 100; return " / ".join(f"{y}: " + " ".join(f"{v:+.0f}" for v in m[m.index.year == y]) for y in sorted(set(m.index.year)))
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "rows": rows(); print(round(time.time() - t0), "s"); sys.exit()
    if ARGS[0] == "matrix": matrix(); print(round(time.time() - t0), "s"); sys.exit()
    if ARGS[0] == "fit": fit(ARGS[1], ARGS[2], int(ARGS[3]), ARGS[4]); print(round(time.time() - t0), "s"); sys.exit()
    dry = ARGS[0] == "dry"
    if dry: A, B, LAST, PARTS = "2024-01-01", "2025-01-01", "2024-12-31", (("first half", "2024-01", "2024-06"), ("second half", "2024-07", "2024-12"), ("last quarter", "2024-10", "2024-12")); _X = G2.Z.load(2); p = np.load("/dev/shm/i7_2.npy").astype(float)
    else: assert ARGS[0] == "test" and not os.path.exists(OUT), "the test has been run"; A, B, LAST, PARTS = "2025-01-01", "2026-12-22", "2026-11-30", (("2025", "2025-01", "2025-12"), ("2026", "2026-01", "2026-11-30"), ("Jun-Nov 2026", "2026-06", "2026-11-30")); _X, p = B1.load(3)
    E = {"new": extra(p.shape, dry), "yardstick": extra(p.shape, dry, "had")} | ({} if dry else {"new, fitted once": extra(p.shape, dry, once=True)}); a0 = int(np.searchsorted(_X["G"]["t"], pd.Timestamp(A))); print("the second stage speaks for", {n: round(float((x[a0:] != 0).sum() / np.isfinite(p[a0:]).sum()), 3) for n, x in E.items()}, "of the forecasts", round(time.time() - t0), "s", flush=True); NAMES = ("app", *E)
    def book(j): l, n = j; return j, np.nan_to_num(A3.trade(_X, p + (FROZEN["weight"] * E[n] if n != "app" else 0.), **{**Z41.FROZEN["set"], **LEVEL[l]})).astype(np.float32)
    globals()["book"] = book
    with get_context("fork").Pool(4 if dry else 2) as Q: _W = dict(Q.imap_unordered(book, [(l, n) for l in LEVEL for n in NAMES]))
    print("books", round(time.time() - t0), "s", flush=True)
    with get_context("fork").Pool(4 if dry else 3) as Q: O = {j: (d, s) for j, d, s in Q.imap_unordered(one, [(l, n, m, c) for m in (5000., 200.) for l in LEVEL for n in NAMES for c in COSTS])}
    dry or pd.to_pickle(dict(R=O), OUT); ok = []
    for m in (5000., 200.):
        for l in LEVEL:
            for c in COSTS:
                (a, x_), (b, y_) = O[l, "app", m, c], O[l, "new", m, c]; u, v = a[:LAST], b[:LAST]; luck = float(Z41.alone(np.log1p(v) - np.log1p(u))); g = {n: D1.month(v[i:k]) - D1.month(u[i:k]) for n, i, k in PARTS}; deep = D1.fall(u) - D1.fall(v)
                print(f"{l}, ${m:,.0f}, {c}\n   the app: {line(a)}; {x_}\n   the new: {line(b)}; {y_}\n   luck p {luck:.3f}, fall {deep * 100:+.1f} points" + ("" if dry else f" | 1 to 21 December: {(1 + a['2026-12':]).prod() - 1:+.1%} | {(1 + b['2026-12':]).prod() - 1:+.1%}"), flush=True)
                for n in NAMES[2:]: v, w_ = O[l, n, m, c]; v = v[:LAST]; print(f"   ({n}: {line(v)}; luck p {float(Z41.alone(np.log1p(v) - np.log1p(u))):.3f})", flush=True)
                if not dry: ok.append(g["2026"] > 0 and g["Jun-Nov 2026"] > 0 and g["2025"] >= -.03 and deep <= (.03 if m > 500 else .05) and (luck <= .05 or m <= 500))
    for l in LEVEL: print(f"{l}, $200, by month\n   the app {bymonth(O[l, 'app', 200., 'limit'][0])}\n   the new {bymonth(O[l, 'new', 200., 'limit'][0])}")
    dry or print("PASSED:", all(ok), ok); print(round(time.time() - t0), "s")
