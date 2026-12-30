# twenty-third search (PROTOCOL23.md, item 1): what it is worth to be in the book before the full hour, from single trades (Binance aggTrades) on coin-days drawn at random. The trades are those of the book decided at the mark (rounds/k2.py); the same trades are sent out at different moments, all measured from the price at the mark. Minutes flatter who comes early; this does not.
# usage: UNI=all k3.py get MARK COINDAYS SHARD NSHARDS -> /dev/shm/k1/k3_MARK_SHARD.npz | k3.py read MARK
import os, sys, time, glob; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.z33 as Z, limits as L
from spread_sample import day, limit
OUT = "/dev/shm/k1"; LATE = (0, 15, 30, 60, 90, 120, 150, 180, 240, 300)      # seconds from the mark; mark 57: 60 is two minutes before the full hour, 300 is when the app sends them today
def jobs(mark, n):
    V = []
    for k in (1, 2):
        X = Z.load(k); G = X["G"]; Q = np.load(f"{OUT}/w_{k}_{mark}_{2 if mark == 0 else 1}.npz")["Q"]; a = int(np.searchsorted(G["t"], pd.Timestamp("2022-07-01") if k == 1 else pd.Timestamp(X["A"]))); b = int(np.searchsorted(G["t"], pd.Timestamp(X["B"]))); t, i = np.nonzero(np.abs(Q[a:b]) > 1e-5); t = t + a; V.append(pd.DataFrame({"at": pd.DatetimeIndex(G["t"])[t] + pd.Timedelta(minutes=mark), "s": np.array(G["syms"])[i], "q": Q[t, i].astype(float), "k": k}))
    x = pd.concat(V, ignore_index=True); x = x[~x.s.isin(["BTCUSDT", "ETHUSDT"])]; x["d"] = x["at"].dt.strftime("%Y-%m-%d"); g = x.groupby(["s", "d"]); w = g.q.apply(lambda q: np.abs(q).sum()); r = np.random.default_rng(23); pick = r.choice(len(w), n, replace=False, p=(w / w.sum()).values); ix = g.indices; return [(*w.index[j], x.iloc[ix[w.index[j]]][["at", "q", "k"]].values.tolist()) for j in pick]
def one(a):
    s, d, rows = a; x = day(s, d); f = f"{L.HOME}/lim/{s}_{d[:7]}.npz"
    if x is None or not os.path.exists(f): return []
    t, p, q, sold = x; z = np.load(f); tick = float(z["tick"]); M = z["x"].reshape(-1, 3)[(int(d[8:]) - 1) * 1440:int(d[8:]) * 1440]; o = []
    for at, size, k in rows:
        t0 = pd.Timestamp(at).value // 10 ** 6; sd = 1 if size > 0 else -1; i = np.searchsorted(t, t0)
        if i == 0 or t[-1] < t0 + 22 * 60000: continue
        ref = p[i - 1]; r = [k, size]
        for D in LATE:
            i = np.searchsorted(t, t0 + D * 1000); u = p[i - 1]; c = [limit(t, p, sold, t0 + D * 1000, u, tick, sd, e) for e in (False, True)]; a = sd * (u / ref - 1); r += [a] + [(1 + a) * (1 + y[0]) - 1 + (L.MAKER if y[2] else L.TAKER + 1e-4) for y in c]
        o.append(r)
    return o
if __name__ == "__main__":
    t0 = time.time(); what, mark = ARGS[0], int(ARGS[1])
    if what == "get":
        from concurrent.futures import ThreadPoolExecutor
        n, i, m = map(int, ARGS[2:5]); J = jobs(mark, n)[i::m]; R = []; print(len(J), "coin-days", round(time.time() - t0), "s", flush=True)
        with ThreadPoolExecutor(4) as ex:
            for q, r in enumerate(ex.map(one, J)):
                R += [(*x, q * m + i) for x in r]
                if q % 25 == 24: np.savez(f"{OUT}/k3_{mark}_{i}.npz", r=np.array(R, float)); print(q + 1, len(R), round(time.time() - t0), "s", flush=True)
        np.savez(f"{OUT}/k3_{mark}_{i}.npz", r=np.array(R, float)); print("done", len(R), round(time.time() - t0), "s", flush=True)
    else:
        r = np.vstack([np.load(f)["r"] for f in sorted(glob.glob(f"{OUT}/k3_{mark}_[0-9].npz"))]); base = LATE.index((60 - mark) * 60 + 120 if mark else 120); print(f"{len(r)} trades on {len(np.unique(r[:, -1]))} coin-days, decided at minute {mark}; seconds from the mark: the price has gone the trade's way | a limit order costs, last in the queue | first in the queue; bps from the price at the mark, against {LATE[base]} s (+- over coin-days)")
        for k in (0, 1, 2):
            q = r if k == 0 else r[r[:, 0] == k]; w = np.minimum(np.abs(q[:, 1]), .04); x = np.clip(q[:, 2:-1].reshape(len(q), len(LATE), 3) * 1e4, -500, 500); g = pd.factorize(q[:, -1])[0]; W = np.bincount(g, w)
            def say(v, u): d = np.bincount(g, w * (v - u)) / w.sum(); return f"{np.average(v, weights=w):6.2f} ({np.average(v - u, weights=w):+.2f} +- {d.std() * len(d) ** .5:.2f})"
            print(("both", "2022-07..2023-12", "2024")[k], len(q)); [print(f"   {D:4d} s: " + " | ".join(say(x[:, j, c], x[:, base, c]) for c in range(3))) for j, D in enumerate(LATE)]
