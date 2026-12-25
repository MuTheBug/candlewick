# twenty-first search: a second stage that nobody refits. Fitted once, then its leaves learn as they go, as the app's own trees do (rounds/a15.py). Choosing years only.
# usage: UNI=all i9.py fit END KIND SEED (END: 2022-01-01, 2023-01-01 or 2024-01-01: fitted on what is known then -> /dev/shm/i9_END_KIND_SEED.npz: in which leaf every later row falls) | i9.py look END [ETA:CAP:BACK ...] | i9.py keep END ETA:CAP:BACK NAME (-> /dev/shm/i6_NAME.npy, for i5.py and i7.py)
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.i2 as I2, rounds.a15 as A15
S = "/dev/shm/i6"; ST = (("raw", 1), ("raw", 2), ("place", 1), ("place", 2)); PAR = dict(objective="l2", learning_rate=.03, num_leaves=31, min_data_in_leaf=3000, feature_fraction=.3, bagging_fraction=.3, bagging_freq=1, lambda_l2=50., max_bin=63, verbose=-1)
def target(z, end): y = .5 * (np.nan_to_num(z["y12"]) + np.nan_to_num(z["y24"])).astype(np.float64); m = z["mix"].astype(np.float64); tr = pd.DatetimeIndex(z["time"]) < pd.Timestamp(end) - pd.Timedelta(hours=48); g = (y[tr] * m[tr]).sum() / (m[tr] ** 2).sum(); return tr, y - g * m
def fit(end, kind, seed, threads=4):
    import lightgbm as lgb
    z = I2.rows(); tr, e = target(z, end); F = np.load(f"{S}_{kind}.npy", mmap_mode="r"); n = int(tr.sum()); assert tr[:n].all(); B = lgb.train({**PAR, "seed": seed, "num_threads": threads}, lgb.Dataset(np.asarray(F[:n]), e[:n].astype(np.float32), free_raw_data=True), 200); a = int(np.searchsorted(z["time"], np.datetime64(end))); L = B.predict(np.asarray(F[a:]), pred_leaf=True, num_threads=threads).astype(np.uint8).T; V = np.zeros((200, 31))
    for t, tree in enumerate(B.dump_model()["tree_info"]):
        q = [tree["tree_structure"]]
        while q:
            d = q.pop()
            if "leaf_index" in d: V[t, d["leaf_index"]] = d["leaf_value"]
            else: q += [d["left_child"], d["right_child"]] if "left_child" in d else []
    p = V[np.arange(200)[:, None], L[:, ::97]].sum(0); assert np.abs(p - B.predict(np.asarray(F[a:][::97]))).max() < 1e-9; np.savez(f"/dev/shm/i9_{end}_{kind}_{seed}.npz", L=L, V=V, a=a); print(end, kind, seed, n, "rows ->", L.shape[1])
def hours(z): return ((z["time"] - np.datetime64("2020-01-01")) // np.timedelta64(1, "h")).astype(np.int64) - 1
def learn(end, eta, cap, back, kinds=ST):      # the mean of the four, each with leaves of its own that learn from the hour's rows 26 hours later
    z = I2.rows(); _, e = target(z, end); ti = hours(z); o = []
    for k, s in kinds:
        q = np.load(f"/dev/shm/i9_{end}_{k}_{s}.npz"); a = int(q["a"]); t = ti[a:]; y = e[a:]; ok = np.isfinite(y); assert ((t + 1) % 4 == (t[0] + 1) % 4).all(); f = A15.online(q["L"], t - (t[0] + 1) % 4, y, ok, q["V"], eta, cap, 0., back, 24, 0, 4, np.zeros(99999), True)[0] if eta else q["V"][np.arange(200)[:, None], q["L"]].sum(0); o.append(f)
    r = np.full(len(e), np.nan, np.float32); r[a:] = np.mean(o, 0); return r
def worth(z, s, m, w):      # beyond the forecasts, 12 and 24 hours
    hr = pd.factorize(z["time"][w])[0]; c = np.bincount(hr); own = lambda x: x - (np.bincount(hr, x) / c)[hr]; b, g = own(m[w]), own(s[w].astype(float)); gb = g - (g * b).sum() / (b * b).sum() * b; r = []
    for H in ("y12", "y24"): y = own(np.nan_to_num(z[H][w]).astype(float)); e = y - (y * b).sum() / (b * b).sum() * b; r.append((e * gb).sum() / np.sqrt((e * e).sum() * (gb * gb).sum()))
    return r
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "fit": fit(ARGS[1], ARGS[2], int(ARGS[3]), int(os.environ.get("THREADS", 4)))
    else:
        W = [tuple(float(x) for x in w.split(":")) for w in (ARGS[2:3] if ARGS[0] == "keep" else ARGS[2:])]
        if ARGS[0] == "keep": np.save(f"{S}_{ARGS[3]}.npy", learn(ARGS[1], *W[0]))
        else:
            from multiprocessing import get_context
            z = I2.rows(); T = pd.DatetimeIndex(z["time"]); P = z["part"]; m = np.concatenate([np.load(f"/dev/shm/i7_{q}.npy")[p["t"], p["i"]] for q, p in zip((1, 2), P)]).astype(float); halves = [h for h in pd.date_range("2022-01-01", "2024-07-01", freq="6MS") if h >= pd.Timestamp(ARGS[1])]; A15.online(np.zeros((1, 8), np.uint8), np.arange(8) * 4 + 3, np.zeros(8), np.ones(8, bool), np.zeros((1, 2)), 1e-5, .1, 0., 0., 24, 0, 4, np.zeros(9), True)
            def job(w): return w, learn(ARGS[1], *w)
            globals()["job"] = job; print(f"fitted to {ARGS[1]}: worth beyond the forecasts over 12 / 24 hours, by half-year from " + ", ".join(h.strftime("%Y-%m") for h in halves))
            with get_context("fork").Pool(4) as Q:
                for w, s in Q.imap(job, W): print(f"   step {w[0]:g}, at most {w[1]:g} of the errors, back {w[2]:g}: " + " | ".join("{:+.4f} / {:+.4f}".format(*worth(z, s, m, (T >= h) & (T < h + pd.DateOffset(months=6)) & np.isfinite(s) & np.isfinite(m))) for h in halves), flush=True)
    print(round(time.time() - t0), "s")
