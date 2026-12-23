"""What market and limit orders really paid, from single trades: for a sample of the app's trades (coin, day), Binance's aggTrades of that day. usage: spread_sample.py FILE(x12.npz or x13.npz) COINDAYS SHARD NSHARDS -> data/spread_<FILE>_<SHARD>.npz
For each of the app's trades that day, from two minutes after the decision: the last price before; the first trade in the order's own direction after it (what a small market order pays); the quoted spread (neighbouring trades of opposite direction within a second);
a limit order one tick better than the last price, moved every minute, at most 15 minutes: filled when a trade goes a tick through it ("through": last in the queue) or when a trade against it reaches it ("reached": first in the queue)"""
import io, os, sys, time, zipfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np, pandas as pd, limits as L
from fetch import S, B
D = L.HOME
def day(s, d):
    for n in range(4):
        try:
            r = S.get(f"{B}/data/futures/um/daily/aggTrades/{s}/{s}-aggTrades-{d}.zip", timeout=120)
            if r.status_code == 404: return None
            r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); raw = z.read(z.namelist()[0]); h = raw[:3] == b"agg"; x = pd.read_csv(io.BytesIO(raw), header=0 if h else None, names=["id", "p", "q", "f", "l", "t", "sold"], usecols=["p", "q", "t", "sold"]); return x.t.values.astype(np.int64), x.p.values.astype(float), x.q.values.astype(float), x.sold.astype(str).str.lower().eq("true").values
        except Exception: time.sleep(1 + n)
    return None
def limit(t, p, sold, t0, p0, tick, s, reached):      # price paid against p0, minutes waited, limit fill?
    last = p0; P = p0 - s * tick
    for m in range(15):
        a, b = np.searchsorted(t, [t0 + m * 60000, t0 + (m + 1) * 60000]); q = p[a:b]
        hit = np.where((P - q) * s >= (0 if reached else tick * .999))[0] if not reached else np.where(((P - q) * s >= -tick * 1e-3) & (sold[a:b] == (s > 0)))[0]
        if len(hit): return s * (P / p0 - 1), m + (t[a + hit[0]] - t0 - m * 60000) / 60000, True
        if len(q): last = q[-1]
        P = last - s * tick
    return s * (last / p0 - 1), 15., False
def one(a):
    s, d, rows = a; x = day(s, d)
    if x is None: return []
    t, p, q, sold = x; o = []; mid = np.where((sold[1:] != sold[:-1]) & (t[1:] - t[:-1] <= 1000))[0]; sp = np.abs(p[mid + 1] - p[mid]) * np.where((p[mid + 1] - p[mid]) * np.where(sold[mid + 1], -1, 1) >= 0, 1, -1) / p[mid]
    for k, hour, side, size, tick, p0 in rows:
        t0 = pd.Timestamp(d).value // 10 ** 6 + hour * 3600000 + 120000; i = np.searchsorted(t, t0)
        if i == 0 or i >= len(t): continue
        own = np.where(sold[i:i + 5000] == (side < 0))[0]
        if not len(own): continue
        j = i + own[0]; near = (t[mid] > t0 - 300000) & (t[mid] < t0 + 300000); u = p[i - 1]; v = limit(t, p, sold, t0, u, tick, side, False); w = limit(t, p, sold, t0, u, tick, side, True); c5 = q[j:j + 1] @ p[j:j + 1]; o.append((k, u / p0 - 1, side * (p[j] / u - 1), (t[j] - t0) / 1000, sp[near].mean() if near.any() else np.nan, *v, *w, c5))
    return o
if __name__ == "__main__":
    f, n, i, m = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]); z = np.load(f"{D}/{f}.npz", allow_pickle=True); z = {k: z[k] for k in ("t", "i", "q", "day", "hour", "tick", "p0", "syms")}; key = pd.Series(np.arange(len(z["t"]))).groupby([z["syms"][z["i"]], z["day"].astype(str)]).indices; ks = sorted(key); pick = [ks[j] for j in np.random.default_rng(12).permutation(len(ks))[:n]][i::m]; t = time.time()
    jobs = [(s, d, [(k, int(z["hour"][k]), 1 if z["q"][k] > 0 else -1, abs(z["q"][k]), float(z["tick"][k]), float(z["p0"][k])) for k in key[s, d]]) for s, d in pick]
    with ThreadPoolExecutor(4) as ex: R = [r for x in ex.map(one, jobs) for r in x]
    np.savez(f"{D}/spread_{f}_{i}.npz", r=np.array(R, float)); print(i, len(jobs), "coin-days,", len(R), "trades", round(time.time() - t), "s", flush=True)
