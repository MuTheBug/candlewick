# three questions about how the funding of the full hour was put right (rounds/k2.py): which minute is minute 0 of the files, does the optimiser see the correction, how far off are the printed costs (that one: checks/fund_time.py)
# usage: edge_cases.py [minute|optimiser]
import gc, hashlib, os, sys; ARGS = sys.argv[1:]; sys.argv = ["x", "none"]; sys.path[:0] = ["."]
import numpy as np, pandas as pd, rounds.a6 as A6, rounds.a3 as A3, rounds.z41 as Z41, rounds.k13 as K13, rounds.k2 as K2, tails as TL
def minute(coins=("BTCUSDT", "SOLUSDT", "DOGEUSDT", "ARBUSDT", "WIFUSDT"), months=("2025-03", "2026-07")):      # the close of an hour is the close of its last minute: at which place of the hour's 60 minutes does it stand?
    sy = list(np.load(f"{TL.D}/panel.npz", allow_pickle=True)["syms"]); H = np.load(f"{TL.D}/h_c.npy", mmap_mode="r"); hit = np.zeros(60); n = 0
    for s in coins:
        for m in months:
            z = A6.A.minutes(s, m)
            if z is None: print("no minutes of", s, m); continue
            c = z[0][:, 2]; h = len(c) // 60; a = int((pd.Timestamp(m + "-01") - TL.T0).total_seconds() // 3600); y = np.asarray(H[a:a + h, sy.index(s)]); x = c[:h * 60].reshape(h, 60); ok = np.isfinite(y) & np.isfinite(x).all(1); hit += (np.abs(x[ok] / y[ok, None] - 1) < 1e-6).sum(0); n += ok.sum()
    k = np.argsort(-hit)[:2]; print(f"{int(n)} hours of {len(coins)} coins: the close of the hour is that of minute {k[0]} in {hit[k[0]] / n:.2%} (next best: minute {k[1]}, {hit[k[1]] / n:.0%}). So minute k of the files begins at minute k: X[k, 0] is 57:00 to 57:59, the first minute after the full hour is 60")
def optimiser():      # what it is given, with the correction and without (fingerprints, so that only one of the two is in memory)
    mark = lambda x: hashlib.sha256(np.ascontiguousarray(np.asarray(x)).tobytes()).hexdigest(); o = {}
    for f in ("right", "new"):
        K2.FUND = f; X, p = K13.load(3); d = A3.ready(X, p, **{k: v for k, v in {**Z41.FROZEN["set"], **K13.LEVEL["Max"], "kap": 1.1}.items() if k != "eta"}); o[f] = {k: mark(v) for k, v in d.items()}, [mark(x) for x in X["P"]["limit"]]; del X, p, d; gc.collect()
    a, b = o["right"], o["new"]; print(f"all {len(a[0])} inputs of the optimiser are the same to the last bit:", a[0] == b[0], "| the costs that book the result are the same:", a[1] == b[1])
[dict(minute=minute, optimiser=optimiser)[a]() for a in (ARGS or ["minute", "optimiser"])]
