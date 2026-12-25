# twenty-first search: the forecasts of the app's kind of models (those of each January, learning as they go) for 2022-2024, to judge the second stage on top of them (-> /dev/shm/i7_K.npy)
# usage: UNI=all i7.py make | i7.py tell NAME[+NAME..] ...      (names as in rounds/i6.py)
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.i2 as I2
def tell(L):
    z = I2.rows(); T = pd.DatetimeIndex(z["time"]); P = z["part"]; m = np.concatenate([np.load(f"/dev/shm/i7_{q}.npy")[p["t"], p["i"]] for q, p in zip((1, 2), P)]).astype(float); y0 = .5 * (np.nan_to_num(z["y12"]) + np.nan_to_num(z["y24"])).astype(float); m0 = z["mix"].astype(float); K = (y0 * m0).sum() / (m0 * m0).sum(); hr = pd.factorize(z["time"])[0]; mo = pd.factorize(T.strftime("%Y-%m"))[0]; print("on top of the models of each January that learn: correlation with the next 12 and 24 hours, alone and with the second stage at weight .25, .5, .75, 1; beyond them by months (t)")
    for n in L:
        s = np.mean([np.load(f"/dev/shm/i6_{x}.npy").astype(float) for x in n.split("+")], 0); o = []; full = np.isfinite(s) & np.isfinite(m)
        for w in ((T >= "2022") & (T < "2023") & full, (T >= "2023") & (T < "2024") & full, (T >= "2024") & full):
            if not w.any(): o.append("-"); continue
            h = pd.factorize(hr[w])[0]; c = np.bincount(h); own = lambda x: x - (np.bincount(h, x) / c)[h]; b, g = own(m[w]) * K, own(s[w]); r = []
            for H in ("y12", "y24"): t = own(np.nan_to_num(z[H][w]).astype(float)); C = lambda x: (x * t).sum() / np.sqrt((x * x).sum() * (t * t).sum()); e = t - (t * b).sum() / (b * b).sum() * b; gb = g - (g * b).sum() / (b * b).sum() * b; q = mo[w] - mo[w].min(); v = np.bincount(q, gb * e) / np.sqrt(np.bincount(q, gb * gb) * np.bincount(q, e * e)); r.append(f"{C(b):.4f} " + " ".join(f"{C(b + u * g):.4f}" for u in (.25, .5, .75, 1)) + f" {v.mean():+.4f} ({v.mean() / v.std() * len(v) ** .5:+.1f})")
            o.append("; ".join(r))
        print(n + "\n   2022: " + o[0] + "\n   2023: " + o[1] + "\n   2024: " + o[2])
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "make":
        import rounds.g4 as G4, rounds.z33 as Z
        for q in (1, 2): X = Z.load(q); p = np.load(f"{Z.D}/a1_{q}.npz")["p"].astype(float); np.save(f"/dev/shm/i7_{q}.npy", G4.learning(X, p, {1: (2022, 2023), 2: (2024,)}[q]).astype(np.float32)); print(q, round(time.time() - t0), "s", flush=True)
    else: tell(ARGS[1:])
    print(round(time.time() - t0), "s")
