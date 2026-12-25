# twenty-first search (PROTOCOL21.md, rule 3): the second stage of rounds/i2.py as the app could have it: without the net buying (Bybit's candles do not have it), trees and a small network, each fitted on the past alone. Choosing years only.
# usage: UNI=all i6.py data (once) | i6.py fit KIND NAME [SEED] [once]      KIND: raw (trees on the values), place (trees on the places among the coins of the hour), net (network on the places); NAME: app, classic, wyckoff or had, had alone = the yardstick
#        i6.py tell NAME[+NAME..] ...      (-> /dev/shm/i6_KIND_NAME_SEED.npy); once: fitted to the end of 2022 and left alone for two years
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, numba as nb, rounds.i2 as I2
O = "/dev/shm/i6"; HOLD = pd.Timedelta(hours=48)
@nb.njit(parallel=True, cache=True)
def places(F, b, keep):      # each value as its place among the coins of its hour, ties share the mean; keep: columns that are the same for all coins
    o = np.empty_like(F)
    for j in nb.prange(F.shape[1]):
        for k in range(len(b) - 1):
            x = F[b[k]:b[k + 1], j]; n = len(x)
            if keep[j]: o[b[k]:b[k + 1], j] = x; continue
            m = np.isfinite(x); y = np.where(m, x, -1e30); s = np.argsort(y); a = 0
            while a < n:
                e = a
                while e + 1 < n and y[s[e + 1]] == y[s[a]]: e += 1
                for q in range(a, e + 1): o[b[k] + s[q], j] = ((a + e) / 2 + .5) / n - .5 if m[s[q]] else 0.
                a = e + 1
    return o
def data():
    z = I2.rows(); F, N = I2.columns(z, "both"); keep = np.array(["net buying" not in n for n in N]); F, N = F[:, keep], [n for n, k in zip(N, keep) if k]; same = np.array([n.startswith(("Bitcoin:", "average coin:")) for n in N]); hr = pd.factorize(z["time"])[0]; b = np.flatnonzero(np.r_[True, hr[1:] != hr[:-1], True]); np.save(f"{O}_raw.npy", F); P = places(F, b, same); np.save(f"{O}_place.npy", P); np.savez(f"{O}_names.npz", names=np.array(N), same=same); print(F.shape, "the same for all coins:", same.sum(), "places from", P[:, ~same].min(), "to", P[:, ~same].max())
def pick(name, N):
    k = np.zeros(len(N), bool); had = np.array([n.startswith("had ") or n == "the forecasts" for n in N]); cl = np.zeros(len(N), bool); cl[:60] = True; ctx = np.array([n.startswith(("Bitcoin:", "average coin:")) for n in N]); wy = ~had & ~cl; return np.where({"app": had | cl | wy, "classic": had | cl, "wyckoff": had | wy, "had": had, "new": cl | wy | (np.array(N) == "the forecasts")}[name])[0]
def fit(kind, name, seed=1, once=False):
    t0 = time.time(); z = I2.rows(); i = np.load(f"{O}_names.npz"); N = list(i["names"]); k = pick(name, N); A = np.load(f"{O}_{'raw' if kind == 'raw' else 'place'}.npy", mmap_mode="r"); F = np.asarray(A[:, k]) if len(k) < A.shape[1] else np.load(f"{O}_{'raw' if kind == 'raw' else 'place'}.npy"); same = i["same"][k]; T = pd.DatetimeIndex(z["time"]); y = .5 * (np.nan_to_num(z["y12"]) + np.nan_to_num(z["y24"])).astype(np.float64); m = z["mix"].astype(np.float64); out = np.full(len(y), np.nan, np.float32); G = np.zeros(len(k)); Q = pd.DatetimeIndex(["2023-01-01", "2025-01-01"]) if once else I2.Q
    if kind == "net":
        F = np.nan_to_num(F) * 12 ** .5
        if same.any(): F[:, same] = np.clip(F[:, same] / 12 ** .5, -4, 4)
        F[:, -1] = np.clip(z["mix"] / z["mix"].std(), -4, 4) if N[k[-1]] == "the forecasts" else F[:, -1]
    for a, b in zip(Q[:-1], Q[1:]):
        tr = np.where(T < a - HOLD)[0]; te = np.where((T >= a) & (T < b))[0]; g = (y[tr] * m[tr]).sum() / (m[tr] ** 2).sum(); e = (y[tr] - g * m[tr]).astype(np.float32)
        if kind == "net":
            from sklearn.neural_network import MLPRegressor
            M = MLPRegressor(hidden_layer_sizes=(48,), alpha=30., batch_size=4096, learning_rate_init=1e-3, max_iter=4, shuffle=True, random_state=seed); import warnings; warnings.simplefilter("ignore"); s = e.std(); M.fit(F[tr], e / s); out[te] = M.predict(F[te]) * s
        else:
            import lightgbm as lgb
            B = lgb.train(dict(objective="l2", learning_rate=.03, num_leaves=31, min_data_in_leaf=3000, feature_fraction=.3, bagging_fraction=.3, bagging_freq=1, lambda_l2=50., max_bin=63, num_threads=4, verbose=-1, seed=seed), lgb.Dataset(F[tr], e, free_raw_data=True), 200); out[te] = B.predict(F[te], num_threads=4); G += B.feature_importance("gain")
        print(a.date(), len(tr), round(time.time() - t0), "s", flush=True)
    np.save(f"{O}_{kind}_{name}_{seed}{'_once' if once else ''}.npy", out); o = np.argsort(-G)[:12]; print("used most:", "; ".join(f"{N[k[j]]} {G[j] / max(G.sum(), 1e-9):.1%}" for j in o)) if G.sum() else None
def tell(L):
    z = I2.rows(); T = pd.DatetimeIndex(z["time"]); m = z["mix"].astype(float); y0 = .5 * (np.nan_to_num(z["y12"]) + np.nan_to_num(z["y24"])).astype(float); K = (y0 * m).sum() / (m * m).sum(); hr = pd.factorize(z["time"])[0]; mo = pd.factorize(T.strftime("%Y-%m"))[0]; print("correlation with the next 12 and 24 hours: the forecasts alone, with the second stage at weight .25, .5, .75, 1; what it adds beyond them by months (t)")
    for n in L:
        S = [np.load(f"{O}_{x}.npy").astype(float) for x in n.split("+")]; s = np.mean(S, 0); o = []; full = np.isfinite(s)
        for w in ((T >= "2022") & (T < "2023") & full, (T >= "2023") & (T < "2024") & full, (T >= "2024") & full):
            if not w.any(): o.append("-"); continue
            h = pd.factorize(hr[w])[0]; c = np.bincount(h); own = lambda x: x - (np.bincount(h, x) / c)[h]; b, g = own(m[w]) * K, own(s[w]); r = []
            for H in ("y12", "y24"): t = own(np.nan_to_num(z[H][w]).astype(float)); C = lambda x: (x * t).sum() / np.sqrt((x * x).sum() * (t * t).sum()); e = t - (t * b).sum() / (b * b).sum() * b; gb = g - (g * b).sum() / (b * b).sum() * b; q = mo[w] - mo[w].min(); v = np.bincount(q, gb * e) / np.sqrt(np.bincount(q, gb * gb) * np.bincount(q, e * e)); r.append(f"{C(b):.4f} " + " ".join(f"{C(b + u * g):.4f}" for u in (.25, .5, .75, 1)) + f" {v.mean():+.4f} ({v.mean() / v.std() * len(v) ** .5:+.1f})")
            o.append("; ".join(r))
        print(n + "\n   2022: " + o[0] + "\n   2023: " + o[1] + "\n   2024: " + o[2])
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "data": data()
    elif ARGS[0] == "fit": fit(ARGS[1], ARGS[2], *[int(x) for x in ARGS[3:] if x != "once"], once="once" in ARGS)
    else: tell(ARGS[1:])
    print(round(time.time() - t0), "s")
