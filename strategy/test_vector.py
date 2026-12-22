"""Prints the weights tests/test_main.cpp expects for its made-up market (flow_matches_python). The same formulas are in the test."""
import json, os
import numpy as np, pandas as pd
import signals as S, live as V, final as F, bybit_search as B
N, T = 40, 260; j, t = np.arange(N)[None, :], np.arange(T)[:, None]
lc = np.log(100.) + 0.003 * ((j % 7) - 3) * t + 0.05 * (np.sin(.37 * t * (j + 1)) + .5 * np.sin(1.3 * t + j) + 2 * np.sin(.05 * t + j))
c = np.exp(lc); qv = 3e7 * (1 + .5 * np.sin(.11 * t + j)) * np.where(j % 5 == 4, .3, 1.) * (1 + j / 40)
hi, lo = c * (1.01 + .01 * np.sin(t + j)), c * (.985 - .01 * np.cos(2 * t + j)); rv = .03 + .02 * np.sin(.2 * t + 3 * j)
fs = 3e-4 * np.sin(.07 * t + 1.7 * j) + 1e-4 * np.cos(.9 * t * (j % 3 + 1))
gone = (t < np.where(j == 39, 170, np.where(j % 4 == 3, 20 + j, 0))) | ((j == 13) & (t % 37 == 0)) | ((j == 15) & (t >= 250))
for x in (c, hi, lo, qv, rv, fs): x[np.broadcast_to(gone, x.shape)] = np.nan
L = dict(close=c, high=hi, low=lo, qv=qv, tbqv=qv, rv=rv, fsig=fs, dates=pd.date_range("2025-01-01", periods=T), crypto=np.ones(N, bool),
         syms=np.array(["BTCUSDT", "ETHUSDT"] + [f"C{i:02d}USDT" for i in range(2, N)]), tradable=np.isfinite(c))
L["age"] = np.cumsum(L["tradable"], 0) + 1000 * L["tradable"][0]; L["adv"] = np.nan_to_num(pd.DataFrame(qv).rolling(30, min_periods=5).median().values)
nx = np.full_like(c, np.nan); nx[:-1] = c[1:]; L["r"] = np.nan_to_num(nx / c - 1); S.prep(L); B.L = L; B.C.clear(); f = F.FROZEN
W0 = sum(B.build(x) for x in json.load(open(os.path.dirname(os.path.abspath(__file__)) + "/bybit_configs.json"))["frozen"]) / 50
w = S.vol_target(L, W0, V.net(L, W0), f["vt"], max_gross=f["max_gross"], max_w=f["max_w"], max_short=f["max_short"])[-1]
print(",\n".join("    " + ", ".join(f"{x:.12g}" for x in w[i:i + 5]) for i in range(0, N, 5)))
print("daily volatility of coins 0, 2, 13, 16, 39 (the short guard's yardstick):", ", ".join(f"{L['vol'].values[-1, i]:.12g}" for i in (0, 2, 13, 16, 39)))
