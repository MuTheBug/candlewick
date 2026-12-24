"""A made-up market for the C++ tests of the learned engine (tests/test_main.cpp builds the same one): writes what strategy/appengine3.py makes of it.
usage: UNI=all test_vector_learned.py > ../tests/learned_vector.inc      (needs data/full_model.bin and data/plain_model.bin, see learn3.py)"""
import os; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, appengine3 as A, learn3 as L3, rounds.z9 as Z9
def exact(x, y, k, least=None, cor=Z9.cor, T=Z9.T):      # correlations in full precision, as the app has them: with prices that hardly move they are lost in the rounding otherwise
    Z9.T = lambda v, k: (lambda s: s - np.vstack([np.zeros((k, v.shape[1])), s[:-k]]))(np.cumsum(np.asarray(v, float), 0)); o = cor(x.astype(float), y.astype(float), k, least); Z9.T = T; return o
Z9.cor = exact
AT, N = pd.Timestamp("2025-09-18 05:00"), 30; T1 = int(AT.timestamp()) // 3600; FIRST = (T1 // 24 - A.DAYS) * 24; n = T1 - FIRST
def market():
    i, j = np.arange(n)[:, None].astype(float), np.arange(N)[None, :].astype(float); f4 = lambda x: np.asarray(x * np.ones((1, N)), np.float32)
    c = np.exp(np.log(100.) + 0.00002 * ((j % 7) - 3) * i + 0.03 * (np.sin(0.0131 * i * (1 + 0.1 * j)) + 0.5 * np.sin(0.37 * i + j) + 0.4 * np.sin(1.9 * i * (1 + 0.01 * j) + 2 * j)) + (0.5 + 0.05 * j) * (0.02 * np.sin(0.05 * i) + 0.05 * np.sin(0.004 * i)))
    h, l = c * (1.002 + 0.002 * np.sin(i + j)), c * (0.998 - 0.002 * np.cos(2 * i + j)); q = 1e6 * (1 + 0.5 * np.sin(0.13 * i + j)) * (1 + j / 10) * np.exp(0.3 * np.sin(2.3 * i + j)); f = np.where((FIRST + i + 1) % 8 == 0, 1e-4 * (1 + np.sin(0.01 * i + j)), 0.)
    early = (j == 23) & (i < 3000); off = early | ((j == 7) & (i % 311 < 3)) | ((j == 9) & (i >= 4000) & (i < 4010)); c, h, l, q = (f4(np.where(off, np.nan, x)) for x in (c, h, l, q)); f = f4(np.where(early, 0., f)); g = np.arange(n // 4)[:, None].astype(float); p = f4(2e-4 * np.sin(0.02 * g + j))
    k = np.arange((n + 23) // 24)[:, None].astype(float); member = (np.where(j % 5 == 4, k % 50 < 35, True) & ~((j == 23) & (k < 140)) & ~((j == 17) & (k % 40 < 5))) * np.ones((1, N), bool) > 0; adv = np.where(j == 26, 1.2e6, 2e7 * (1 + j / 10)) * (1 + 0.2 * np.sin(0.1 * k + j)); listed = FIRST + np.where(j == 23, 3000, -700. * j - 5000); day = np.arange(n) // 24
    oi = 1e4 * (1 + j) * np.exp(0.2 * np.sin(0.0047 * i * (1 + 0.03 * j) + j) + 0.05 * np.sin(0.05 * i * (1 + 0.02 * j) + 3 * j) + 0.02 * np.sin(1.1 * i * (1 + 0.05 * j) + 2 * j)); acc = np.exp(0.6 + 0.3 * np.sin(5 * j) + 0.12 * np.sin(0.0021 * i * (1 + 0.05 * j) + j) + 0.15 * np.sin(0.02 * i * (1 + 0.03 * j) + j) + 0.03 * np.sin(0.7 * i * (1 + 0.02 * j) + j) + 0.2 * np.sin(0.003 * i))
    gone = ((j == 5) & (i % 97 < 2)) | ((j == 8) & (i >= 4200) & (i < 4300)) | (j == 21) | (i < n - A.CROWD); oi, acc = (f4(np.where(gone, np.nan, x)) for x in (oi, acc)); syms = np.array(["BTCUSDT", "ETHUSDT"] + [f"C{x:02d}USDT" for x in range(2, N)]); top = np.where(j[0] % 3 == 1, 130. + j[0], np.nan)
    return A.ready(dict(raw=c, h=h, l=l, qv=q, fund=f, live=np.isfinite(c), U=member[day], adv=adv[day], age=np.maximum(FIRST + i + 1 - listed, 1.), prem=p, interest=oi, accounts=acc, syms=syms, top=top, t=pd.to_datetime((FIRST + np.arange(n) + 1) * 3600, unit="s"), keep=np.arange(N), first=FIRST, n=n))
def book(W): u = (FIRST + np.arange(n) + 1) // 24 - (T1 // 24 - A.BACK); return 0.05 * np.sin(0.05 * u[:, None] + np.arange(N)[None, :])      # held at each hour: the one decided at the last 00:00
if __name__ == "__main__":
    W, F, Q = market(), L3.read("data/full_model.bin"), L3.read("data/plain_model.bin"); lo = 24 * (n // 24 - A.BACK); full, plain = (np.full((n, N), np.nan) for _ in range(2)); P = []
    for s in np.array_split(np.arange(lo - 1, n), 4): X, names, hi, ci = A.readings(W, s); assert list(names) == F["names"]; P.append((X, hi, ci)); full[hi, ci] = L3.predict(F, X, hi); plain[hi, ci] = L3.predict(Q, X[:, A.plain(names)], hi)
    X, hi, ci = (np.concatenate(x) for x in zip(*P)); L = L3.looks(F, X, hi, full[hi, ci], plain[hi, ci])
    show = lambda name, x: print(f"constexpr double {name}[] = {{\n" + "\n".join("    " + " ".join(("kNaN," if v != v else f"{v:.9g},") for v in x[k:k + 10]) for k in range(0, len(x), 10)) + "\n};"); last = hi == n - 1; at = {c: r for r, c in zip(X[last], ci[last])}
    print("// Written by strategy/test_vector_learned.py: what the Python makes of learnedSynthMarket()."); D = A.decide(W, full, book(W)); E = A.decide(W, plain, book(W)); g = D["side"]
    show("kFull", full[-1]); show("kPlain", plain[-1]); show("kFull9", full[n - 1 - 900]); show("kWeights", D["weights"]); show("kPlainWeights", E["weights"]); show("kVol", g["vol"][-1]); gross = np.abs(D["path"]).sum(1); show("kCrowd", [L["used"], L["known"], L["like"], len(L["odd"])]); show("kRisk", [D["risk"], E["risk"], *gross[[0, 1, 200, 700, -2, -1]]]); [show(f"kReadings{j}", at[j]) for j in (0, 7, 8, 21, 23)]
