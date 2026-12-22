"""A made-up market for the C++ tests of the learned engine (tests/test_main.cpp builds the same one): prints what strategy/appengine.py makes of it."""
import numpy as np, pandas as pd, appengine as A, learn as L, sys
AT = pd.Timestamp("2025-09-18 04:00"); N = 24; n = A.HOURS
def market():
    i, j = np.arange(n)[:, None].astype(float), np.arange(N)[None, :].astype(float); first = int(AT.timestamp()) // 3600 - n
    c = np.exp(np.log(100.) + 0.00002 * ((j % 7) - 3) * i + 0.03 * (np.sin(0.0131 * i * (1 + 0.1 * j)) + 0.5 * np.sin(0.37 * i + j) + 0.4 * np.sin(1.9 * i * (1 + 0.01 * j) + 2 * j)) + (0.5 + 0.05 * j) * (0.02 * np.sin(0.05 * i) + 0.05 * np.sin(0.004 * i)))
    h, l = c * (1.002 + 0.002 * np.sin(i + j)), c * (0.998 - 0.002 * np.cos(2 * i + j)); q = 1e6 * (1 + 0.5 * np.sin(0.13 * i + j)) * (1 + j / 10); f = np.where((first + i) % 8 == 0, 1e-4 * (1 + np.sin(0.01 * i + j)), 0.) * np.ones((1, N))
    off = ((j == 23) & (i < 3000)) | ((j == 7) & (i % 311 < 3)) | ((j == 9) & (i >= 4000) & (i < 4010)); c, h, l, q = (np.where(off, np.nan, x).astype(np.float32) for x in (c, h, l, q)); f = np.where((j == 23) & (i < 3000), 0., f).astype(np.float32); g = np.arange(n // 4)[:, None].astype(float); p = (2e-4 * np.sin(0.02 * g + j)).astype(np.float32)
    day = (first + np.arange(n)) // 24 - first // 24; k = np.arange(day.max() + 1)[:, None].astype(float); member = np.where(j % 5 == 4, k % 50 < 35, True) & ~((j == 23) & (k < 140)); adv = 2e7 * (1 + j / 10) * (1 + 0.2 * np.sin(0.1 * k + j)); listed = first + np.where(j == 23, 3000, -700. * j - 5000)
    W = dict(raw=c.astype(float), h=h, l=l, qv=q, fund=f, live=np.isfinite(c), U=member[day], adv=adv[day], age=(first + i + 1) - listed, prem=p, syms=np.array(["BTCUSDT", "ETHUSDT"] + [f"C{x:02d}USDT" for x in range(2, N)]), t=pd.to_datetime((first + np.arange(n) + 1) * 3600, unit="s")); return A.ready(W)
def book(): u = (np.arange(n // 4)[:, None] // 6).astype(float); j = np.arange(N)[None, :]; return 0.05 * np.sin(0.05 * u + j)
if __name__ == "__main__":
    F = L.read(sys.argv[1] if len(sys.argv) > 1 else "data/engine_model.bin"); W = market(); d = A.decide(W, F, book()); np.set_printoptions(precision=9, suppress=False, linewidth=170); f = lambda x: ", ".join(f"{v:.9g}" for v in x); last = d["hi"] == n - 1; X = d["X"][last]; ci = d["ci"][last]
    print("scales", f([d["engine_scale"], d["scale"]])); print("weights", f(d["weights"])); print("forecasts now", f(np.nan_to_num(d["mu"][-1]))); print("vol", f(d["grid"]["vol"][-1])); [print("inputs of", W["syms"][j], f(X[list(ci).index(j)])) for j in (0, 7, 9, 23)]; w8 = A.decide(W, F, 2 * book(), .8, .5, .1, 6.); print("twice the risk", f(w8["weights"][:6] / d["weights"][:6]))
