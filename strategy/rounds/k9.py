# twenty-third search (PROTOCOL23.md, item 4): more to learn from. The models of a January from the rows of every hour (there since July 2021) instead of every fourth, and from other seeds; looked at on the year that follows, on the rows of every fourth hour, as they are (without learning).
# usage: UNI=all k9.py fit YEAR NAME H SEED every|fourth (trees; -> /dev/shm/k1/m_YEAR_NAMEh_SEED_every.txt) | k9.py nets YEAR every|fourth PASSES:MOST SEED,... | k9.py look YEAR | k9.py mix YEAR
import os, sys, time, glob; os.environ.setdefault("UNI", "all"); os.environ["END"] = "2024-01-01"; os.environ.pop("DATA", None); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, lightgbm as lgb, second_fit as SF, rounds.z21 as Z21
OUT = "/dev/shm/k1"
class Part(lgb.Sequence):
    batch_size = 50000
    def __init__(s, T, i): s.T, s.i = T, i
    def __len__(s): return len(s.i)
    def __getitem__(s, q): return Z21.some(s.T, s.i[q]).astype(np.float64)
def rows(h, all_=False): z = np.load(f"{SF.D}/s2a{f'h{h}' if h else ''}_2024-01-01_rows.npz", allow_pickle=True); return {k: z[k] for k in (("ti", "vol") + tuple(f"{l}{q}" for l in "ye" for q in SF.HS) if all_ else ("ti", "y8", "y12", "y24", "vol"))}
def target(z, nm, h):
    if nm == "qj": u = z["y24"] / (z["vol"] * 24 ** .5); return np.clip(u, -16, 16) - np.clip(u, -4, 4)      # as rounds/z40.py, x
    return np.clip(z[f"y{h}"] / (z["vol"] * h ** .5), -4, 4)
def kept_nets(yr): import rounds.k7 as K7; return K7.nets_of(yr)
def net_rows(yr, way, N0):      # what the networks read, hour by hour: rows of all four phases before the year (way: every) or of every fourth hour (fourth)
    import rounds.a12 as A12
    s = SF.row(f"{yr}-01-01"); Q = range(4 if way == "every" else 1); T = [Z21.table(q) for q in Q]; I = [np.where(t[0] < s - 50)[0] for t in T]; ti = np.concatenate([t[0][i] for t, i in zip(T, I)]); ph = np.concatenate([np.full(len(i), q, np.int8) for q, i in zip(Q, I)]); at = np.concatenate(I); o = np.argsort(ti, kind="stable"); ti, ph, at = ti[o], ph[o], at[o]; assert (np.diff(ph)[np.diff(ti) == 0] == 0).all(); x = np.empty((len(ti), 211), np.float16)
    u, c = np.unique(ti, return_index=True); c = np.r_[c, len(ti)]
    for a in range(0, len(u), 400):
        b = min(a + 400, len(u)); i = np.arange(c[a], c[b]); X = np.empty((len(i), 211), np.float32)
        for q in Q:
            m = ph[i] == q
            if m.any(): X[m] = Z21.some(T[q], at[i[m]])
        x[i] = A12.shaped(X, c[a:b + 1] - c[a], N0)
    Z = [rows(q, True) for q in Q]; Y = np.empty((len(ti), 10), np.float32)
    for q in Q: m = ph == q; Y[m] = np.stack([SF.label(Z[q], l, h)[at[m]] for l in "ye" for h in SF.HS], 1) / N0["sd"]
    return ti, x, Y
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "fit":
        yr, nm, h, seed, way = int(ARGS[1]), ARGS[2], int(ARGS[3]), int(ARGS[4]), ARGS[5]; s = SF.row(f"{yr}-01-01"); S, Y = [], []
        for q in range(4 if way == "every" else 1): T, z = Z21.table(q), rows(q); y = target(z, nm, h); i = np.where((T[0] < s - h - 2) & np.isfinite(y))[0]; S.append(Part(T, i)); Y.append(y[i])
        P = {**Z21.PAR, "seed": seed, "bagging_seed": seed + 100, "feature_fraction_seed": seed + 200, "num_threads": 2, "verbosity": -1, **(dict(learning_rate=.03, num_leaves=15) if nm == "qj" else {})}; P["bagging_fraction"] = P["bagging_fraction"] * len(Y[0]) / sum(map(len, Y)); g = np.random.default_rng(0); k = [np.sort(g.choice(len(p), min(len(p), 400000 // len(S)), replace=False)) for p in S]; ref = lgb.Dataset(np.vstack([p[i] for p, i in zip(S, k)]), np.zeros(sum(map(len, k)), np.float32), params=P).construct(); d = lgb.Dataset(S, np.concatenate(Y).astype(np.float32), reference=ref, params=P).construct(); print(sum(map(len, Y)), "rows, bagging", round(P["bagging_fraction"], 3), round(time.time() - t0), "s", flush=True); lgb.train(P, d, 200).save_model(f"{OUT}/m_{yr}_{nm}{h}_{seed}_{way}.txt"); print("fitted", round(time.time() - t0), "s", flush=True)
    elif ARGS[0] == "nets":      # YEAR every|fourth PASSES:MOST SEED,SEED,...: the small network of second_fit.py; -> n_YEAR_SEED_<way>_<PASSES>-<MOST>.npz, in the shape of the ones there are (their classes and units)
        yr, way, (ep, most), seeds = int(ARGS[1]), ARGS[2], (int(v) for v in ARGS[3].split(":")), [int(v) for v in ARGS[4].split(",")]; N0 = kept_nets(yr)[0]; ti, x, Y = net_rows(yr, way, N0); t, p, n = SF.seat(ti); print(yr, way, x.shape, "hours, coins at most", n, round(time.time() - t0), "s", flush=True)
        for sd in seeds: P = SF.fit_net_rows(x, t, p, n, Y, sd, **{**SF.NET, "epochs": ep, "most": most}); np.savez(f"{OUT}/n_{yr}_{sd}_{way}_{ep}-{most}.npz", **{k: N0[k] for k in ("knots", "sd", "see", "same")}, **{k: np.asarray(v) for k, v in P.items()}); print("net", sd, round(time.time() - t0), "s", flush=True)
    else:      # the year's rows of every fourth hour: trees as the app has them against trees that learned from every hour, alone and in the mix (networks and jumps as they are)
        import rounds.a14 as A14
        yr = int(ARGS[1]); E = "2024-01-01" if yr < 2024 else "2026-12-22"
        if yr >= 2024: import rounds.i2 as I2
        T = Z21.table(0) if yr < 2024 else (lambda: (setattr(Z21, "END", E), Z21.table(0))[1])(); a, b = SF.row(f"{yr}-01-01"), SF.row(f"{yr + 1}-01-01"); i = np.where((T[0] >= a) & (T[0] < b))[0]; ti = T[0][i]; z = np.load(f"{SF.D}/s2a_{E}_rows.npz", allow_pickle=True); y = {h: np.clip(z[f"y{h}"] / (z["vol"] * h ** .5), -4, 4)[i] for h in (8, 12, 24)}; X = Z21.some(T, i)
        def old(n, w): at, p = A14.piece(0, 0, n, str(yr), w); o = np.full(len(T[0]), np.nan); o[at] = p; return o[i]
        trees = (("qm", 8, 2), ("qn", 8, 3), ("qm", 12, 2), ("qn", 12, 3)); A = {(n, h): old(f"{n}{h}", "0:4") for n, h, _ in trees}; N, J = old("nets", "0"), old("qj24", "0:4"); B = {}
        for n, h, sd in trees:
            f = f"{OUT}/m_{yr}_{n}{h}_{sd}_every.txt"
            if os.path.exists(f): B[n, h] = lgb.Booster(model_file=f).predict(X, num_threads=2)
        hr = pd.factorize(ti)[0]; mo = pd.DatetimeIndex(pd.Timestamp("2017-01-01") + pd.to_timedelta(ti + 1, unit="h")).month.values
        def ic(p, h):      # by months: correlation within the hours
            t = np.nan_to_num(y[h]); k = np.isfinite(p) & np.isfinite(y[h]); c = np.maximum(np.bincount(hr, k), 1); own = lambda x: np.where(k, x - (np.bincount(hr, np.where(k, x, 0)) / c)[hr], 0.); u, v = own(p), own(t); return np.array([(u[mo == m] * v[mo == m]).sum() / np.sqrt((u[mo == m] ** 2).sum() * (v[mo == m] ** 2).sum()) for m in range(1, 13)])
        say = lambda tag, p, q: print(f"{yr} {tag:22s} " + " | ".join(f"{h} h: {ic(p, h).mean():.4f} -> {ic(q, h).mean():.4f} ({(lambda d: d.mean() / d.std() * 12 ** .5)(ic(q, h) - ic(p, h)):+.1f})" for h in (8, 12, 24)), flush=True)
        import jax, rounds.a12 as A12; from collections import defaultdict
        N0 = kept_nets(yr)[0]; o = np.argsort(ti, kind="stable"); assert (o == np.arange(len(ti))).all(); u, c = np.unique(ti, return_index=True); c = np.r_[c, len(ti)]; x = np.concatenate([A12.shaped(X[c[a]:c[min(a + 400, len(u))]], c[a:min(a + 400, len(u)) + 1] - c[a], N0) for a in range(0, len(u), 400)]); t, p, n = SF.seat(ti); M = np.zeros(n, np.float32); M[t, p] = 1; f = jax.jit(SF.net); w = np.zeros(10); w[[SF.HS.index(h) for h in (8, 12, 24)]] = [(24 / h) ** .5 / 3 for h in (8, 12, 24)]
        def said(z):      # what a network says of the year's rows, as a day's rate
            P = {k: z[k] for k in A12.KEYS}; out = np.empty(len(ti))
            for a in range(0, len(u), 128): r = slice(c[a], c[min(a + 128, len(u))]); X_ = np.zeros((min(128, len(u) - a), n[1], 211), np.float32); X_[t[r] - a, p[r]] = x[r]; out[r] = (np.asarray(f(P, X_, M[a:a + 128]))[t[r] - a, p[r]] * z["sd"]) @ w
            return out
        W = defaultdict(list); [W[g.split("_", 3)[-1][:-4]].append(said(np.load(g, allow_pickle=True))) for g in sorted(glob.glob(f"{OUT}/n_{yr}_*.npz"))]; W["the app's, checked"] = [said(q) for q in kept_nets(yr)]
        if ARGS[0] == "mix":      # the mixes that are up for choice, each against the app's: 12 and 24 hours by year
            pre = lambda n_, h, sd: lgb.Booster(model_file=f"{OUT}/m_{yr}_{n_}{h}_{sd}_every.txt").predict(X, num_threads=2); there = all(os.path.exists(f"{OUT}/m_{yr}_{n_}{h}_{sd + 10}_every.txt") for n_, h, sd in trees); B2 = {(n_, h): .5 * B[n_, h] + .5 * pre(n_, h, sd + 10) for n_, h, sd in trees} if there else None; T_ = lambda P: .5 * np.mean([P[n_, h] * (24 / h) ** .5 for n_, h, _ in trees], 0); N2 = np.mean(W["every_1-100000"], 0) if "every_1-100000" in W else None; app = T_(A) + .5 * N + J; C = {"new trees": T_(B) + .5 * N + J, "old and new trees": .5 * (T_(A) + T_(B)) + .5 * N + J}
            if there: C["new trees, two seeds each"] = T_(B2) + .5 * N + J
            if N2 is not None: C["new trees, new networks"] = T_(B) + .5 * N2 + J; C["new trees, old and new networks"] = T_(B) + .25 * (N + N2) + J
            if there and N2 is not None: C["two seeds, old and new networks"] = T_(B2) + .25 * (N + N2) + J
            np.save(f"{OUT}/mix_{yr}.npy", {"app": {h: ic(app, h) for h in (8, 12, 24)}, **{k: {h: ic(v, h) for h in (8, 12, 24)} for k, v in C.items()}}); [say(k, app, v) for k, v in C.items()]; sys.exit()
        for g, v in W.items(): v = np.mean(v, 0); say(f"networks {g} ({len(W[g])})", N, v); len(B) == 4 and "checked" not in g and say("   and all of it", (lambda P: .5 * np.mean([P[n_, h] * (24 / h) ** .5 for n_, h, _ in trees], 0))(A) + .5 * N + J, (lambda P: .5 * np.mean([P[n_, h] * (24 / h) ** .5 for n_, h, _ in trees], 0))(B) + .5 * v + J)
        g = f"{OUT}/m_{yr}_qj24_2_every.txt"
        if os.path.exists(g): v = lgb.Booster(model_file=g).predict(X, num_threads=2); say("jumps", J, v); len(B) == 4 and [say(f"   and trees, networks {q}", (lambda P: .5 * np.mean([P[n_, h] * (24 / h) ** .5 for n_, h, _ in trees], 0))(A) + .5 * N + J, (lambda P: .5 * np.mean([P[n_, h] * (24 / h) ** .5 for n_, h, _ in trees], 0))(B) + .5 * np.mean(W[q], 0) + v) for q in W]
        for k in B: say(f"{k[0]} {k[1]} h", A[k], B[k])
        if len(B) == 4: m = lambda P: .5 * np.mean([P[n, h] * (24 / h) ** .5 for n, h, _ in trees], 0); say("the four trees", m(A), m(B)); say("the whole mix", m(A) + .5 * N + J, m(B) + .5 * N + J)
        elif B: k = list(B); m = lambda P: np.mean([P[q] * (24 / q[1]) ** .5 for q in k], 0); rest = [q for q in A if q not in B]; r = lambda P: .5 * np.mean([P[q] * (24 / q[1]) ** .5 for q in k] + [A[q] * (24 / q[1]) ** .5 for q in rest], 0) + .5 * N + J; say("those there", m(A), m(B)); say("the whole mix", r(A), r(B))
        print(round(time.time() - t0), "s")
