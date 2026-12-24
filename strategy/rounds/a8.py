# sixteenth search: the first order sooner after the hour, in the whole simulation. usage: UNI=all a8.py make FIRST (minutes from the hour's end to the order: 0 or 1 -> data/a8_K_FIRST.npz) | sooner
import sys, time
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.a3 as A3, rounds.a6 as A6
def costs(X, k, first): c = np.load(f"{Z.D}/a8_{k}_{first}.npz")["cost"]; return {n: tuple(np.where(np.isfinite(c[r, u]), c[r, u], X["P"][n][u]).astype(np.float64) for u in (0, 1)) for r, n in enumerate(X["P"])}
def sooner(first):      # the stretches with orders that begin `first` minutes after the hour
    for k in (1, 2): Z._X.setdefault(k, Z.load(k)); Z._X[k] = {**Z._X[k], "P": costs(Z._X[k], k, first)}
if __name__ == "__main__":
    t = time.time()
    if sys.argv[1] == "make":
        f = int(sys.argv[2])
        for k, (_, C) in A6.make([0], first=f).items(): np.savez(f"{Z.D}/a8_{k}_{f}.npz", cost=C[:, :, :, 0]); print(k, C.shape, "bps, middle", (np.nanmedian(C, (1, 2, 3, 4)) * 1e4).round(2), round(time.time() - t), "s", flush=True)
    if sys.argv[1] == "sooner":
        for f in map(int, sys.argv[2:] or (1, 0)): sooner(f); A3.go([(f"orders {f} minutes after the hour, as now", {}), (f"orders {f} minutes after the hour, price 2% an hour", dict(eta=.02))])
    print(round(time.time() - t), "s")
