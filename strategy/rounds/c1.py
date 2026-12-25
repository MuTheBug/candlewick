# seventeenth search (PROTOCOL17.md): the app's forecasts with a lower floor of turnover: the readings of the app's own window (appengine3.py) for every coin over the floor, the models of January 2025 learning by the app's rule (learn3.py learning), month by month to December 2026.
# usage: UNI=small DATA=data/new END=2026-12-22 c1.py FLOOR [MONTHS] [PROCS]      FLOOR in millions of dollars a day: 1 (the app: 400 coins), .5 or .3 (600 coins)      -> data/c1_<FLOOR>.npz: forecasts [hour, coin] from 2025-01-01 on
# the runs of the seventeenth search (data/c1_.5.npz) had a slip here: 400 coins at most under the lower floor too (found and mended on 25 December 2026, nineteenth search)
import os, sys, time, pickle, gc, ctypes; os.environ.setdefault("UNI", "small")
import numpy as np, pandas as pd, numba as nb, tails as TL, relearn as RL, second_fit as SF, learn as L, learn3 as L3, rounds.w4 as W4, appengine3 as A, rounds.a13 as A13, rounds.a21 as A21
END, FROM = "2026-12-22", "2025-01-01"; HOLD = 30      # hours of the month before that a month begins with: their outcomes are still to come
hour = lambda d: int((pd.Timestamp(d) - TL.T0) // pd.Timedelta(hours=1)) - 1      # the row that is known at d
def models(at="2025-01-01"):      # the nine models of a month as they were fitted for the search, in the form of learn3.read: trees as [(weight, hours or 0, trees)], networks
    import lightgbm as lgb
    T = []
    for n, h, w in [(n, h, .5 * (24 / h) ** .5 / len(L3.TREES)) for n, h, _ in L3.TREES] + [("qj_x24", 24, 1.)]:
        t = lgb.Booster(model_file=f"{SF.D}/models/z10a_{END}_{n}_{at}.txt").dump_model()["tree_info"]; b = b"".join(L.packed(x) for x in t); M, _ = L.unpacked(b, 0, len(t)); T.append((w, 0 if n == "qj_x24" else h, M))
    N = [dict(np.load(f"{SF.D}/models/z10a_{END}_{L3.ITS[f'net{s}']}_{at}.npz")) for s in L3.NETS]; H = [SF.HS.index(h) for h in L3.OUT]; assert all((n["same"] == N[0]["same"]).all() and (n["knots"] == N[0]["knots"]).all() for n in N); same = N[0]["same"]
    return dict(models=T, same=same, knots=N[0]["knots"], sd=[float(N[0]["sd"][j]) for j in H], nets=[{k: np.asarray(n[k], float) if k not in ("c", "cb") else np.asarray(n[k][..., H], float) for k in ("a", "ab", "b", "bb", "c", "cb")} for n in N])
@nb.njit(cache=True)
def leaves(X, f, m, l, r, th, at, o):      # all trees of a model one after the other: at: where each begins
    for t in range(len(at) - 1):
        a0 = at[t]; one = at[t + 1] - at[t] == 0
        for i in range(len(X)):
            if one: o[t, i] = 0; continue
            a = 0
            while a >= 0:
                q = a0 + a; x = X[i, f[q]]; mt = m[q] >> 1; x = 0. if np.isnan(x) and mt != 2 else x; gone = np.isnan(x) if mt == 2 else (mt == 1 and abs(x) <= 1e-35); a = l[q] if (((m[q] & 1) != 0) if gone else x <= th[q]) else r[q]
            o[t, i] = ~a
def speaks(M, X):      # [tree, row]: which leaf speaks
    c = lambda k, ty: np.concatenate([np.asarray(nd[k]) for nd, _ in M]).astype(ty); o = np.empty((len(M), len(X)), np.uint8); leaves(X, c("f", np.int64), c("m", np.int64), c("l", np.int64), c("r", np.int64), c("t", np.float64), np.r_[0, np.cumsum([len(nd["f"]) for nd, _ in M])], o); return o
@nb.njit(cache=True)
def online(L, ti, y, ok, v, eta, cap, h, late, every, first):      # rounds/a15.py online with the leaves as they are by now (the app), one month at a time: v is changed in place. first: forecasts from this row on; the lessons: of the hours whose outcomes become known from there on
    n = L.shape[1]; T = L.shape[0]; K = v.shape[1]; f = np.zeros(n); a = first; j = 0; G = np.zeros((T, K)); e = np.zeros(4096)
    while j < a and ti[j] + h + late < ti[a]: j += 1
    while a < n:
        b = a
        while b < n and ti[b] == ti[a]: b += 1
        while j < a and ti[j] + h + late <= ti[a]:
            q = j
            while q < a and ti[q] == ti[j]: q += 1
            if (ti[j] + 1) % every == 0:
                c = 0
                for i in range(j, q):
                    z = 0.
                    if ok[i]:
                        for t in range(T): z += v[t, L[t, i]]
                        c += 1
                    e[i - j] = z
                if c > 9:
                    s = 0.
                    for i in range(j, q):
                        if ok[i]: s += y[i] - e[i - j]
                    s /= c; ee = 0.
                    for i in range(j, q): e[i - j] = y[i] - e[i - j] - s if ok[i] else 0.; ee += e[i - j] ** 2
                    G[:] = 0.
                    for t in range(T):
                        for i in range(j, q): G[t, L[t, i]] += e[i - j]
                    r = 0.
                    for t in range(T):
                        for k in range(K): r += G[t, k] ** 2
                    r *= eta / max(ee, 1e-12); g = eta * min(1., cap / max(r, 1e-12))
                    for t in range(T):
                        for k in range(K): v[t, k] += g * G[t, k]
            j = q
        for i in range(a, b):
            z = 0.
            for t in range(T): z += v[t, L[t, i]]
            f[i] = z
        a = b
    return f
def month(a):      # the readings of one month's hours and those before it, as the models see them, and what became of the coins
    (m, floor, top), t = a, time.time(); lo = hour(m); hi = min(hour(pd.Timestamp(m) + pd.DateOffset(months=1)), _G["n"]); lo0 = lo - HOLD; days = A.DAYS + (hi - lo0) // 24 + 1; U = (_G["adv"] >= floor) & _G["U0"]; rk = np.where(U, -_G["adv"], np.inf); U = U if top >= 600 else U & (rk.argsort(1).argsort(1) < top); G = {**_G, "U": U}; A.CROWD = 3600 + hi - lo0; W = A.window(G, _P, _W, hi - 1, days); r0 = lo0 - W["first"]; s = np.arange(r0, W["n"]); X, names, hr, ci = A.readings(W, s); Y = A.outcomes(W, X, names, hr, ci); X = X.astype(np.float32); f = f"{_OUT}/{m}.npz"
    np.savez(f + ".tmp.npz", X=X, hr=(hr + W["first"]).astype(np.int64), ci=W["keep"][ci].astype(np.int32), first=lo, names=np.array(names), **{f"y{h}": Y[h].astype(np.float32) for h in Y}); os.replace(f + ".tmp.npz", f); sh = X.shape; del G, W, X, Y; gc.collect(); ctypes.CDLL("libc.so.6").malloc_trim(0); return m, sh, round(time.time() - t)
def run(floor, months, procs, tag):
    from multiprocessing import get_context
    global _G, _P, _W, _OUT; t = time.time(); top = 400 if floor >= 1e6 else 600; _G = TL.load(END, 600, 14, 3e5); _G["U0"] = _G["U"]; _P = RL.premium(_G); _W = W4.crowd_data(_G); _OUT = f"/dev/shm/c1_{tag}"; os.makedirs(_OUT, exist_ok=True); F = models(); print("data", _G["U"].shape, round(time.time() - t), "s", flush=True); w = np.array([(24 / h) ** .5 / len(L3.OUT) * .5 / len(F["nets"]) * s for h, s in zip(L3.OUT, F["sd"])])
    V = [np.zeros((len(M), 256)) for _, _, M in F["models"]]
    for v, (_, _, M) in zip(V, F["models"]):
        for q, (_, lv) in enumerate(M): v[q, :len(lv)] = lv
    z = lambda n: {k: np.zeros_like(x) for k, x in n.items()}; S = [dict(k=0, m=z(n), v=z(n)) for n in F["nets"]]; at = hour(FROM) + 1; n0 = at - 1; out = np.full((_G["n"] - n0, len(_G["syms"])), np.nan, np.float32); names0 = None
    keep = f"{SF.D}/c1_{tag}.pkl"      # what was learned up to the end of a month: a run that was cut off goes on from there
    if os.path.exists(keep): x = pickle.load(open(keep, "rb")); V, S, F["nets"], names0 = x["V"], x["S"], x["nets"], x["names"]; out[:] = np.load(f"{SF.D}/c1_{tag}.npz", allow_pickle=True)["p"]; months = [m for m in months if m > x["upto"]]; print("goes on after", x["upto"], flush=True)
    with get_context("fork").Pool(procs) as Q:      # begun while nothing else runs: one that is forked later waits forever for a lock this process holds just then (numba's)
        jobs, todo = [], [(m, floor, top) for m in months]
        while todo or jobs:
            while todo and len(jobs) < procs + 1: jobs.append(Q.apply_async(month, (todo.pop(0),)))      # not far ahead of the learning: a month's readings take 300 MB
            m, sh, sec = jobs.pop(0).get(); f = f"{_OUT}/{m}.npz"; d = np.load(f); X, hr, ci, a = d["X"], d["hr"], d["ci"], int(d["first"]); names0 = names0 if names0 is not None else list(d["names"]); assert names0 == list(d["names"]); first = int(np.searchsorted(hr, a)); P = np.zeros(len(X))
            for v, (sc, h, M) in zip(V, F["models"]):
                I = speaks(M, X)
                if h: P += sc * online(I, hr, np.nan_to_num(d[f"y{h}"]).astype(float), np.isfinite(d[f"y{h}"]), v, L3.ETA, L3.CAP, h, L3.LATE, L3.EVERY, first)
                else: P += sc * total(I, v)
            q = A13_seen(F, X, hr); u, b = np.unique(hr, return_index=True); b = np.r_[b, len(hr)]; where = {k: slice(b[i], b[i + 1]) for i, k in enumerate(u)}; y = np.stack([d[f"y{h}"] / s for h, s in zip(L3.OUT, F["sd"])], 1).astype(float)
            for n, s in zip(F["nets"], S):
                for k in u[u >= a]:
                    if k >= at and (k + 1) % L3.EVERY == 0 and k - L3.BEHIND in where: r = where[k - L3.BEHIND]; np.isfinite(y[r]).sum() >= L3.FEW * y.shape[1] and L3.lesson(n, s, q[r], y[r])
                    P[where[k]] += L3.net(n, q[where[k]])[0] @ w
            k = hr >= a; out[hr[k] - n0, ci[k]] = P[k]; os.remove(f); print(m, sh, sec, "s of work,", round(time.time() - t), "s", flush=True); np.savez(f"{SF.D}/c1_{tag}.npz", p=out, first=n0, syms=_G["syms"], upto=str(m)); pickle.dump(dict(V=V, S=S, nets=F["nets"], names=names0, upto=str(m)), open(keep + ".tmp", "wb")); os.replace(keep + ".tmp", keep)
@nb.njit(cache=True)
def total(I, v):
    o = np.zeros(I.shape[1])
    for t in range(I.shape[0]):
        for i in range(I.shape[1]): o[i] += v[t, I[t, i]]
    return o
def A13_seen(F, X, hr):      # what the networks see (rounds/z60.py sees)
    import rounds.z43 as Z43
    _, c = np.unique(hr, return_index=True); return np.hstack([SF.bell(X[:, F["same"]], F["knots"]), Z43.places(X[:, ~F["same"]].astype(np.float32), np.r_[c, len(hr)])]).astype(float)
if __name__ == "__main__":
    fl = float(sys.argv[1]); M = [str(d.date()) for d in pd.date_range(FROM, END, freq="MS")]; M = M[:int(sys.argv[2])] if len(sys.argv) > 2 and int(sys.argv[2]) else M; run(fl * 1e6, M, int(sys.argv[3]) if len(sys.argv) > 3 else 3, sys.argv[1] + ("" if len(sys.argv) < 5 else sys.argv[4]))
