# twenty-first search (PROTOCOL21.md, rule 3): one second stage from all readings of rounds/i1.py that forecasts what the app's forecasts miss, fitted every quarter on the past alone; the yardstick is the same from the 87 readings the models have already. Choosing years only.
# usage: UNI=all i2.py old | new | both | classic | wyckoff [places]      (rounds/i1.py make 1, make 2 first; -> /dev/shm/i2_NAME.npy), then i2.py tell
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd
R = "/dev/shm/i1"; Q = pd.date_range("2022-01-01", "2025-01-01", freq="QS"); HOLD = 48
def rows():
    Z = [dict(np.load(f"{R}_{q}.npz", allow_pickle=True)) for q in (1, 2)]; z = {k: np.concatenate([a[k] for a in Z]) for k in ("time", "mix", "y4", "y12", "y24", "y48")}; z["n"] = [len(a["t"]) for a in Z]; z["names"] = list(Z[0]["names"]); z["part"] = Z; return z
def had(z):      # the 87 readings of the app's models on the same rows
    f = f"{R}_had.npy"
    if not os.path.exists(f):
        import rounds.z33 as Z33; O = np.lib.format.open_memmap(f + ".tmp.npy", "w+", np.float32, (sum(z["n"]), 87)); a = 0
        for q, p in zip((1, 2), z["part"]):
            X = Z33.load(q); e = np.load(f"data/e1_{q}.npz", allow_pickle=True); lo = X["lo"]; at = {s: i for i, s in enumerate(e["syms"])}; done = np.zeros(len(p["t"]), bool); key = p["t"].astype(np.int64) * 2000 + p["i"]; o = np.argsort(key)
            for h in range(4):
                _, r = Z33.rows(X, h); t = r["ti"] - lo; ok = (t >= 0) & (t % 4 == p["t"][0] % 4)
                if not ok.any(): continue
                c = np.array([at.get(s, -1) for s in r["syms"]])[r["ci"]]; ok &= c >= 0; j = np.where(ok)[0]; k = t[j].astype(np.int64) * 2000 + c[j]; s = np.searchsorted(key[o], k); s[s >= len(key)] = 0; m = key[o][s] == k; F = np.load(f"data/s2a{'h' + str(h) if h else ''}_{X['end']}_X.npy", mmap_mode="r"); w = o[s[m]]; b = np.argsort(j[m]); O[a + w[b]] = F[j[m][b]]; done[w] = True
            print(q, "rows with the 87 readings:", round(done.mean(), 4), flush=True); a += len(p["t"])
        O.flush(); os.rename(f + ".tmp.npy", f)
    return np.load(f, mmap_mode="r")
def columns(z, what):
    n = z["names"]; new = np.concatenate([np.load(f"{R}_{q}_F.npy") for q in (1, 2)]); k = {"classic": range(60), "wyckoff": range(60, len(n)), "new": range(len(n)), "both": range(len(n)), "old": []}[what]; C = [new[:, list(k)]] if len(k) else []; N = [n[i] for i in k]
    if what in ("old", "both"): C.append(np.asarray(had(z))); N += [f"had {i}" for i in range(87)]
    return np.column_stack(C + [z["mix"][:, None]]), N + ["the forecasts"]
def places(F, hour):      # each reading as its place among the coins of the hour
    o = np.empty_like(F); b = np.flatnonzero(np.r_[True, hour[1:] != hour[:-1], True])
    for a, e in zip(b[:-1], b[1:]): x = F[a:e]; o[a:e] = (np.argsort(np.argsort(x, 0), 0) + .5) / (e - a)
    return o
def fit(what, how):
    import lightgbm as lgb
    t0 = time.time(); z = rows(); F, N = columns(z, what); F = places(F, z["time"]) if how else F; T = pd.DatetimeIndex(z["time"]); y = .5 * (np.nan_to_num(z["y12"]) + np.nan_to_num(z["y24"])).astype(np.float64); m = z["mix"].astype(np.float64); out = np.full(len(y), np.nan, np.float32); G = np.zeros(len(N)); print(what, how, F.shape, round(time.time() - t0), "s", flush=True)
    for a, b in zip(Q[:-1], Q[1:]):
        tr = np.where(T < a - pd.Timedelta(hours=HOLD))[0]; te = np.where((T >= a) & (T < b))[0]; k = (y[tr] * m[tr]).sum() / (m[tr] ** 2).sum(); d = lgb.Dataset(F[tr], (y[tr] - k * m[tr]).astype(np.float32), free_raw_data=True)
        B = lgb.train(dict(objective="l2", learning_rate=.03, num_leaves=31, min_data_in_leaf=3000, feature_fraction=.3, bagging_fraction=.3, bagging_freq=1, lambda_l2=50., max_bin=63, num_threads=4, verbose=-1, seed=1), d, 200); out[te] = B.predict(F[te], num_threads=4); G += B.feature_importance("gain"); print(a.date(), len(tr), round(time.time() - t0), "s", flush=True)
    np.save(f"/dev/shm/i2_{what}{'_places' if how else ''}.npy", out); o = np.argsort(-G)[:14]; print("used most:", "; ".join(f"{N[i]} {G[i] / G.sum():.0%}" for i in o))
def tell():
    import glob
    z = rows(); T = pd.DatetimeIndex(z["time"]); hr = pd.factorize(z["time"])[0]; cnt = np.bincount(hr); m = z["mix"].astype(np.float64); mo = pd.factorize(T.strftime("%Y-%m"))[0]; print("correlation with what comes, by the hour's own mean: the forecasts | with the second stage; what it adds beyond them, mean of the months (t)")
    for f in sorted(glob.glob("/dev/shm/i2_*.npy")):
        s = np.load(f).astype(np.float64); L = []
        for n, w in (("2022-23", (T >= "2022") & (T < "2024")), ("2024", T >= "2024")):
            c = np.bincount(hr[w], minlength=len(cnt)); own = lambda x: x - (np.bincount(hr[w], x, len(cnt)) / np.maximum(c, 1))[hr[w]]; b, g = own(m[w]), own(s[w])
            for H in (4, 12, 24, 48):
                y = own(np.nan_to_num(z[f"y{H}"][w]).astype(np.float64)); C = lambda x: (x * y).sum() / np.sqrt((x * x).sum() * (y * y).sum()); k = (y * b).sum() / (b * b).sum(); e, gb = y - k * b, g - (g * b).sum() / (b * b).sum() * b; q = mo[w] - mo[w].min(); r = np.bincount(q, gb * e) / np.sqrt(np.bincount(q, gb * gb) * np.bincount(q, e * e)); kk = .055 * 1.; L.append(f"{H} h {C(b):.4f} | {C(b * K + g):.4f} ({r.mean():+.4f}, t {r.mean() / r.std() * len(r) ** .5:+.1f})")
        print(f"{os.path.basename(f)[3:-4]:16s} 2022-23: " + "; ".join(L[:4]) + "\n" + " " * 17 + "2024:    " + "; ".join(L[4:]))
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "tell": z = rows(); y = .5 * (np.nan_to_num(z["y12"]) + np.nan_to_num(z["y24"])).astype(np.float64); m = z["mix"].astype(np.float64); K = (y * m).sum() / (m * m).sum(); tell()
    else: fit(ARGS[0], len(ARGS) > 1)
    print(round(time.time() - t0), "s")
