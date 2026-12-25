# nineteenth search (PROTOCOL19.md): forecasts of the second stage, as [hour, coin] for rounds/e3.py. usage: UNI=all e4.py ridge | weights   -> /dev/shm/e4_<NAME>_<1|2>.npy
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, rounds.e2 as E2
SETS = {"own": ("mix", "app", "lags"), "moves": ("mix", "app", "lags", "moves", "minutes"), "gap": ("mix", "app", "lags", "moves", "minutes", "gap"), "all": ("mix", "app", "lags", "moves", "minutes", "gap", "more")}
def save(name, S, P, half=0.):      # as large on the whole as the mix; the first months from the mix; half: share of the mix kept
    M = [np.asarray(s.F[:, 0], np.float64) for s in S]; w = np.isfinite(P[0]); k = M[0][w].std() / P[0][w].std()
    for q, (s, p, m) in enumerate(zip(S, P, M)): x = np.where(np.isfinite(p), p * k, m); x = half * m + (1 - half) * x; o = np.full(s.z["shape"], np.nan, np.float32); o[s.z["t"], s.z["i"]] = x; np.save(f"/dev/shm/e4_{name}_{q + 1}.npy", o)
if __name__ == "__main__":
    t0 = time.time(); S = [E2.T(1), E2.T(2)]; C = S[0].cols; at = lambda g: [k for k, (a, _) in enumerate(C) if a in g]
    if sys.argv[1] == "ridge":
        Q, sd = E2.grams(S, ["y8", "y12", "y24"])
        for n, g in SETS.items():
            for y in ("y8", "y12"): P, _ = E2.walk(S, Q, sd, at(g), y); save(f"{n}_{y}", S, P); save(f"{n}_{y}_half", S, P, .5); print(n, y, E2.quality(S, P), round(time.time() - t0), "s", flush=True)
    if sys.argv[1] == "weights":      # the app's own forecasts, weighed differently: (trees 8 h, trees 12 h, networks 8, 12, 24 h, jumps)
        W = {"third": (1 / 6, 1 / 6, 2 / 9, 2 / 9, 2 / 9, 1), "third12": (0, 1 / 3, 2 / 9, 2 / 9, 2 / 9, 1), "third1224": (1 / 6, 1 / 6, 0, 1 / 3, 1 / 3, 1), "slow": (0, 1 / 3, 0, 0, 2 / 3, 1), "slowhalf": (0, 1 / 2, 0, 0, 1 / 2, 1), "mid": (0, 1 / 2, 0, 1 / 4, 1 / 4, 1)}; ix = [[n for _, n in C].index(a) for a in E2.APP]; D = [[np.asarray(s.F[:, k], np.float64) for k in ix] for s in S]
        for n, w in W.items(): P = [sum(x * d for x, d in zip(w, d_)) for d_ in D]; save(n, S, P); print(n, E2.quality(S, P), round(time.time() - t0), "s", flush=True)
