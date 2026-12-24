# sixteenth search: how many seconds after the data must an order be out? The app's trades of 2022-07..2024-12 followed trade by trade (Binance aggTrades) on coin-days drawn at random, by how much they trade.
# usage: UNI=all a9.py get COINDAYS SHARD NSHARDS -> data/a9_SHARD.npz | a9.py read
import sys, time, glob
import numpy as np, pandas as pd, rounds.z33 as Z, limits as L
from spread_sample import day, limit
LATE = (0, 2, 5, 10, 15, 20, 30, 45, 60, 90, 120)
def jobs(n):
    J = {}; V = []
    for k in (1, 2):
        z = np.load(f"{Z.D}/a2_{k}.npz"); x = pd.DataFrame(z["x"][:, [0, 1, 2, z["names"].tolist().index("tick")]], columns=["t", "i", "q", "tick"]); X = Z.load(k); G = X["G"]; x["at"] = G["t"][x.t.values.astype(int)]; x["s"] = np.array(G["syms"])[x.i.values.astype(int)]; x["pf"] = G["pf"][x.t.values.astype(int), x.i.values.astype(int)]; x = x[(x["at"] >= "2022-07-01") & ~x.s.isin(["BTCUSDT", "ETHUSDT"])]; V.append(x)
    x = pd.concat(V); x["d"] = x["at"].dt.strftime("%Y-%m-%d"); g = x.groupby(["s", "d"]); w = g.q.apply(lambda q: np.abs(q).sum()); r = np.random.default_rng(16); pick = r.choice(len(w), n, replace=False, p=(w / w.sum()).values); ks = [w.index[j] for j in pick]; ix = g.indices; return [(s, d, x.iloc[ix[s, d]][["at", "q", "tick", "pf"]].values.tolist()) for s, d in ks]
def one(a):
    s, d, rows = a; x = day(s, d)
    if x is None: return []
    t, p, q, sold = x; o = []
    for at, size, tk, pf in rows:
        t0 = pd.Timestamp(at).value // 10 ** 6; sd = 1 if size > 0 else -1; i = np.searchsorted(t, t0)
        if i == 0 or t[-1] < t0 + 18 * 60000: continue
        ref = p[i - 1]; tick = tk * pf; r = [size, ref]
        for D in LATE:
            i = np.searchsorted(t, t0 + D * 1000); u = p[i - 1]; own = np.where(sold[i:i + 3000] == (sd < 0))[0]; c, m, f = limit(t, p, sold, t0 + D * 1000, u, tick, sd, False); c2, _, f2 = limit(t, p, sold, t0 + D * 1000, u, tick, sd, True); a = sd * (u / ref - 1); r += [a, (1 + a) * (1 + c) - 1 + (L.MAKER if f else L.TAKER), (1 + a) * (1 + c2) - 1 + (L.MAKER if f2 else L.TAKER), sd * (p[i + own[0]] / ref - 1) + L.TAKER if len(own) else np.nan]
        o.append(r)
    return o
if __name__ == "__main__":
    t = time.time()
    if sys.argv[1] == "get":
        from concurrent.futures import ThreadPoolExecutor
        n, i, m = map(int, sys.argv[2:5]); J = jobs(n)[i::m]; R = []
        with ThreadPoolExecutor(3) as ex:
            for q, r in enumerate(ex.map(one, J)):
                R += r
                if q % 25 == 24: np.savez(f"{Z.D}/a9_{i}.npz", r=np.array(R)); print(q + 1, len(R), round(time.time() - t), "s", flush=True)
        np.savez(f"{Z.D}/a9_{i}.npz", r=np.array(R)); print("done", len(R), round(time.time() - t), "s", flush=True)
    else:
        r = np.vstack([np.load(f)["r"] for f in sorted(glob.glob(f"{Z.D}/a9_[0-9].npz"))]); w = np.minimum(np.abs(r[:, 0]), .02); x = r[:, 2:].reshape(len(r), len(LATE), 4) * 1e4; x = np.clip(x, -500, 500); a = lambda v: np.average(v, weights=w); se = lambda v: np.sqrt((w * w * (v - a(v)) ** 2).sum()) / w.sum(); print(len(r), "trades; seconds after the hour's end: the price has gone the trade's way | a limit order costs, last in the queue | first in the queue | at market (bps, all from the price at the hour's end; +- against 120 seconds)")
        for j, D in enumerate(LATE): print(f"{D:4d}: " + " | ".join(f"{a(x[:, j, q]):6.2f} ({a(x[:, j, q] - x[:, -1, q]):+.2f} +- {se(x[:, j, q] - x[:, -1, q]):.2f})" for q in range(4)))
