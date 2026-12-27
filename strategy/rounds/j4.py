# twenty-second search (PROTOCOL22.md, rules 4 and 5): each school added to the forecasts by the second stage of rounds/i6.py, against the same second stage without it. Choosing years only.
# usage: UNI=all j4.py data (once; rounds/j1.py make 1, make 2 and rounds/i7.py make first) | j4.py fit SEEDS NAME ... (-> /dev/shm/j4_KIND_NAME_SEED.npy; NAME: had = the yardstick, a school, all, or schools joined by +; spaces as _; NAME!: a placebo) | j4.py tell [NAME ...]; YEARLY=1: fitted every January only, as the app would (-> j4y_...)
# two kinds of fits: on the values and on the places among the coins of the hour; every half-year on the past alone
import os, sys, time, glob; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.i2 as I2; I2.R = "/dev/shm/j1"
O = "/dev/shm/j4"; YEARLY = bool(os.environ.get("YEARLY")); Q = pd.date_range("2022-01-01", "2025-01-01", freq="YS" if YEARLY else "6MS"); HOLD = pd.Timedelta(hours=48)
def data():
    import rounds.i6 as I6
    z = I2.rows(); n = len(z["mix"]); m = len(z["names"]); H = I2.had(z); F = np.lib.format.open_memmap(f"{O}_raw.npy", "w+", np.float32, (n, m + 88)); a = 0
    for q in (1, 2): x = np.load(f"{I2.R}_{q}_F.npy", mmap_mode="r"); F[a:a + len(x), :m] = x; a += len(x)
    F[:, m:m + 87] = H; F[:, m + 87] = z["mix"]; N = np.array([str(x) for x in z["names"]] + [f"had | {i}" for i in range(87)] + ["had | the forecasts"]); same = np.array(["the averages' trend" in x or "bullish percent" in x for x in N]); hr = pd.factorize(z["time"])[0]; b = np.flatnonzero(np.r_[True, hr[1:] != hr[:-1], True]); P = np.lib.format.open_memmap(f"{O}_place.npy", "w+", np.float32, F.shape)
    for c in range(0, F.shape[1], 64): P[:, c:c + 64] = I6.places(np.asarray(F[:, c:c + 64]), b, same[c:c + 64])
    np.savez(f"{O}_names.npz", names=N, same=same); print(F.shape, "the same for all coins:", int(same.sum()))
    for q in (1, 2): os.remove(f"{I2.R}_{q}_F.npy")      # the same numbers are in the new file
def pick(name, N):
    w = {x.replace("_", " ") for x in name.rstrip("!").split("+")}; s = np.array([x.split(" | ")[0] for x in N]); assert w <= set(s) | {"all"}, w; return np.where((s == "had") | np.isin(s, list(w)) | ("all" in w))[0]
PAR = dict(objective="l2", learning_rate=.03, num_leaves=31, min_data_in_leaf=3000, feature_fraction=.3, bagging_fraction=.3, bagging_freq=1, lambda_l2=50., max_bin=63, verbose=-1)
def fit(j):
    import lightgbm as lgb
    name, kind, seed, thr = j; f = f"{O}{'y' if YEARLY else ''}_{kind}_{name}_{seed}.npy"
    if os.path.exists(f): return name, kind, seed, 0., ""
    t0 = time.time(); z = I2.rows(); i = np.load(f"{O}_names.npz"); N = i["names"]; k = pick(name, N); A = np.load(f"{O}_{kind}.npy", mmap_mode="r"); F = np.empty((len(A), len(k)), np.float32)
    for c, x in enumerate(k): F[:, c] = A[:, x]
    if name[-1] == "!":      # placebo: in every hour each coin gets the school's readings of another coin drawn by lot
        h = pd.factorize(z["time"])[0]; p = np.lexsort((np.random.default_rng(seed).random(len(h)), h)); q = np.argsort(h, kind="stable"); r = np.empty(len(h), np.int64); r[q] = p
        for c, x in enumerate(k):
            if not N[x].startswith("had"): F[:, c] = F[r, c]
    T = pd.DatetimeIndex(z["time"]); assert T.is_monotonic_increasing; y = .5 * (np.nan_to_num(z["y12"]) + np.nan_to_num(z["y24"])).astype(np.float64); m = z["mix"].astype(np.float64); out = np.full(len(y), np.nan, np.float32); G = np.zeros(len(k)); par = {**PAR, "seed": seed, "num_threads": thr}
    for a, b in zip(Q[:-1], Q[1:]):
        n, u, v = (int(np.searchsorted(T, x)) for x in (a - HOLD, a, b)); tr, te = slice(0, n), slice(u, v); g = (y[tr] * m[tr]).sum() / (m[tr] ** 2).sum(); B = lgb.train(par, lgb.Dataset(F[tr], (y[tr] - g * m[tr]).astype(np.float32), free_raw_data=True), 200); out[te] = B.predict(F[te], num_threads=thr); G += B.feature_importance("gain")
    np.save(f, out); o = np.argsort(-G)[:3]; new = ~np.char.startswith(N[k].astype(str), "had"); return name, kind, seed, time.time() - t0, f"{G[new].sum() / G.sum():.0%} of the gain from the school; " + "; ".join(f"{N[k[x]]} {G[x] / G.sum():.0%}" for x in np.where(new)[0][np.argsort(-G[new])[:3]])
def on_top():      # the forecasts of the app's kind of models on the same rows
    z = I2.rows(); return z, np.concatenate([np.load(f"/dev/shm/i7_{q}.npy")[p["t"], p["i"]] for q, p in zip((1, 2), z["part"])]).astype(float)
def monthly(z, m, S, w=.5):      # correlation of forecast + w x second stage with the next 12 and 24 hours, by month (each hour's own mean taken out); S: name -> second stage
    T = pd.DatetimeIndex(z["time"]); y0 = .5 * (np.nan_to_num(z["y12"]) + np.nan_to_num(z["y24"])).astype(float); m0 = z["mix"].astype(float); K = (y0 * m0).sum() / (m0 * m0).sum(); ok = np.asarray(T >= "2022") & np.isfinite(m); h = pd.factorize(T[ok])[0]; c = np.bincount(h); own = lambda x: x - (np.bincount(h, x) / c)[h]; mo = pd.factorize(T[ok].strftime("%Y-%m"))[0]; months = pd.PeriodIndex(pd.unique(T[ok].strftime("%Y-%m")), freq="M"); Y = {H: own(np.nan_to_num(z[H][ok]).astype(float)) for H in ("y12", "y24")}; o = {}
    for n, s in S.items():
        f = own(m[ok] * K + (0 if s is None else w * np.nan_to_num(s[ok])))
        for H, y in Y.items(): o[n, H] = pd.Series(np.bincount(mo, f * y) / np.sqrt(np.bincount(mo, f * f) * np.bincount(mo, y * y)), months)
    return o
def stage(name, pre=O):      # NAME, or NAME@34 for the fits with seeds 3 and 4 only
    name, _, w = name.partition("@"); f = sorted(glob.glob(f"{pre}_*_{name}_[{w or '12'}].npy")); return np.mean([np.load(x).astype(float) for x in f], 0), len(f)
def tell(L):
    z, m = on_top(); L = L or sorted({os.path.basename(f)[3:-6].split("_", 1)[1] for f in glob.glob(f"{O}_*_[0-9].npy")} - {"had"}); S = {n: stage(n) for n in ["had"] + L}; print("fits:", {n: k for n, (_, k) in S.items()}); o = monthly(z, m, {"none": None, **{n: s for n, (s, _) in S.items()}}); per = lambda x: [x[(x.index.year >= a) & (x.index.year <= b)].mean() for a, b in ((2022, 2022), (2023, 2023), (2024, 2024))]; t = lambda x: x.mean() / x.std() * len(x) ** .5
    print("on top of the app's kind of models, second stage at half: mean of the months' correlation with the next 12 | 24 hours, 2022 2023 2024"); print(f"{'the forecasts alone':18s} " + " | ".join(" ".join(f"{v:.4f}" for v in per(o['none', H])) for H in ("y12", "y24")))
    print(f"{'the yardstick':18s} " + " | ".join(" ".join(f"{v:.4f}" for v in per(o['had', H])) for H in ("y12", "y24"))); print("less the yardstick (x 10,000), and the t of the months' differences, both horizons together")
    R = []
    for n in L:
        d = {H: (o[n, H] - o["had", H]) * 1e4 for H in ("y12", "y24")}; b = (d["y12"] + d["y24"]) / 2; e = [v for H in d for v in (d[H][d[H].index.year < 2024].mean(), d[H][d[H].index.year == 2024].mean())]; R.append((t(b), n, d, min(e) > 0 and t(b) >= 2))
    for v, n, d, ok in sorted(R, key=lambda x: -x[0]): print(f"   {n.replace('_', ' '):18s} " + " | ".join(" ".join(f"{x:+5.1f}" for x in per(d[H])) for H in d) + f"   t {v:+.1f}" + ("   <- helps" if ok else ""))
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "data": data()
    elif ARGS[0] == "fit":
        from multiprocessing import get_context
        n = int(os.environ.get("PROCS", "4")); J = [(x, k, int(s), max(4 // n, 1)) for s in ARGS[1] for x in ARGS[2:] for k in ("raw", "place")]
        with get_context("spawn").Pool(n) as P:
            for a, k, s, sec, txt in P.imap_unordered(fit, J, chunksize=1): print(f"{a} {k} {s}: {sec:.0f} s; {txt}", flush=True)
    else: tell(ARGS[1:])
    print(round(time.time() - t0), "s")
