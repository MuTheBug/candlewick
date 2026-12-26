# Forecast 1D scores (v2 "sign+btc+htf" design) as a date x coin table on echobot's daily grid.
#   val:  weights fit 2020-2022 (judge 2023)     test: weights fit 2020-2023 (judge 2024-2026)
# usage: python3 -I scores.py SP
import sys, numpy as np, pandas as pd
SP = sys.argv[1]
syms = open(SP + "/gain/panel/symbols.txt").read().split(); BTC = syms.index("BTCUSDT")
c = pd.read_pickle(SP + "/echo/data/c.pkl")
assert [s + "USDT" for s in c.columns] == syms
Z0 = np.load(SP + "/fc/f24.npz")
X, ti, si = Z0["X"], Z0["ti"].astype(int), Z0["si"].astype(int)
NF = X.shape[1]
out = {}
for phase, f, row in (("val", "w4_val_sign_btc_htf.npz", None), ("test", "w_v2.npz", 3)):
    w = np.load(SP + "/fc/" + f, allow_pickle=True)
    W = w["W"] if row is None else w["W"][row]
    Z = np.clip((X - w["mu"]) / w["sd"], -4, 4); Z[~np.isfinite(Z)] = 0
    T = c.shape[0]
    bz = np.zeros((T, NF)); bh = np.zeros(T)
    b = si == BTC; bz[ti[b]] = Z[b]; bh[ti[b]] = 1
    A = np.hstack([Z, bz[ti], bh[ti][:, None], np.zeros((len(ti), NF + 1)), np.ones((len(ti), 1))])
    p = A @ W
    M = np.full(c.shape, np.nan); M[ti, si] = p
    out[phase] = pd.DataFrame(M, index=c.index, columns=c.columns)
    print(phase, "rows", len(p), "score sd", p.std().round(4))
pd.to_pickle(out, SP + "/fbook/scores.pkl")
