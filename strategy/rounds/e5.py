# nineteenth search (PROTOCOL19.md): what the app's limit orders cost where little is traded. Bybit's own trades cannot be had here, so Binance's thinnest markets stand in for markets of the same turnover on Bybit: single trades (aggTrades) of coin-days drawn at random, an order each way two minutes after every full hour.
# usage: UNI=small DATA=data/new END=2026-12-22 e5.py get SHARD NSHARDS [COINDAYS A GROUP] -> data/e5_SHARD.npz | e5.py read
import os, sys, time, glob; os.environ.setdefault("UNI", "small"); os.environ.setdefault("DATA", "data/new")
import numpy as np, pandas as pd, limits as L
from concurrent.futures import ThreadPoolExecutor
GROUPS = ((.3e6, .5e6), (.5e6, 1e6), (1e6, 1.5e6), (1.5e6, 3e6), (4.3e6, 14.3e6)); A, B = "2025-07-01", "2026-12-01"      # Binance's own turnover a day (median of 30 days): the first three as thin as the coins in question would be on Bybit; the fourth is what the simulator took for them (Binance's market of a coin that trades 0.35 of it on Bybit); the last the same for coins of $1.5M to $5M
def draw(n):
    import tails as TL; G = TL.load("2026-12-22", 10 ** 6, 14, 1.); t = pd.DatetimeIndex(G["t"]); d = np.arange(23, len(t), 24); d = d[(t[d] >= A) & (t[d] < B)]; own = G["adv"][d] / TL.LIQ; live = G["U"][d] & np.isfinite(G["c"][np.minimum(d + 24, G["n"] - 1)]); r = np.random.default_rng(19); J = []
    for g, (lo, hi) in enumerate(GROUPS):
        k, i = np.nonzero(live & (own >= lo) & (own < hi)); p = r.permutation(len(k))[:n]; J += [(g, G["syms"][i[q]], str(t[d[k[q]]].date()), float(own[k[q], i[q]])) for q in p]; print(f"${lo / 1e6:g}M to ${hi / 1e6:g}M: {len(k)} coin-days, {len(set(i))} coins", flush=True)
    return [J[j] for j in r.permutation(len(J))]
def one(j):
    from spread_sample import day, limit
    g, s, d, own = j; x = day(s, d); f = f"{L.HOME}/lim/{s}_{d[:7]}.npz"
    if x is None or not len(x[0]) or not os.path.exists(f): return []
    t, p, q, sold = x; z = np.load(f); tick = float(z["tick"]); M = z["x"].reshape(-1, 3)[(int(d[8:]) - 1) * 1440:int(d[8:]) * 1440]; o = []; mid = np.where((sold[1:] != sold[:-1]) & (t[1:] - t[:-1] <= 1000))[0]; sp = np.abs(p[mid + 1] - p[mid]) * np.where((p[mid + 1] - p[mid]) * np.where(sold[mid + 1], -1, 1) >= 0, 1, -1) / p[mid]; half = float(sp.mean()) / 2 if len(sp) else np.nan; usd = float((p * q).sum())
    for h in range(23):
        t0 = pd.Timestamp(d).value // 10 ** 6 + h * 3600000 + 120000; i = np.searchsorted(t, t0)
        if i == 0 or i >= len(t): continue
        u = p[i - 1]; age = (t0 - t[i - 1]) / 1000; far = t0 + 60 * 60000; e = np.searchsorted(t, far); later = p[max(e - 1, i - 1)]      # the last price an hour on
        for side in (1, -1):
            own_ = np.where(sold[i:i + 5000] == (side < 0))[0]; mk = side * (p[i + own_[0]] / u - 1) if len(own_) else np.nan; r = []
            for reached in (False, True):
                c, w, lim = limit(t, p, sold, t0, u, tick, side, reached)
                if not lim:      # what is left goes at market: the next trade in its direction
                    a = np.searchsorted(t, t0 + 15 * 60000); k = np.where(sold[a:a + 5000] == (side < 0))[0]; c = side * (p[a + k[0]] / u - 1) if len(k) else c + 3 * half
                r += [c + (L.MAKER if lim else L.TAKER), w, lim]
            m0 = h * 60; X = M[None, m0:m0 + 60]; X = np.pad(X, ((0, 0), (0, 240 - X.shape[1]), (0, 0)), constant_values=np.nan) if X.shape[1] < 240 else X; c0 = X[0, 1, 2]; sim = (np.nan, False)
            if c0 == c0: cc, li, _ = L.fill(X.astype(np.float64), np.array([float(c0)]), np.array([tick]), np.array([float(side)]), 0., 1, 15, 0.); sim = (float(cc[0]), bool(li[0]))
            o.append((g, own, usd, h, side, tick / u, half, age, mk + L.TAKER, *r, *sim, later / u - 1))
    return o
COLS = ["group", "own", "usd", "hour", "side", "tick", "half", "age", "market", "last", "last_min", "last_lim", "first", "first_min", "first_lim", "sim", "sim_lim", "hour_on"]
if __name__ == "__main__":
    t0 = time.time()
    if sys.argv[1] == "get":
        i, m = int(sys.argv[2]), int(sys.argv[3]); J = draw(int(sys.argv[4]) if len(sys.argv) > 4 else 200)[i::m]; R = []
        with ThreadPoolExecutor(6) as ex:
            for q, r in enumerate(ex.map(one, J)): R += [(*x, q * m + i) for x in r]
        np.savez(f"{L.HOME}/e5_{i}.npz", r=np.array(R, float)); print("done", len(J), "coin-days", len(R), "orders", round(time.time() - t0), "s")
    else:
        x = pd.DataFrame(np.vstack([np.load(f)["r"] for f in sorted(glob.glob(f"{L.HOME}/e5_[0-9].npz"))]), columns=COLS + ["day"]); slip = 3e-4 * np.sqrt(1e8 / (x.own * .35)).clip(1e-4, 50e-4); x["simcost"] = x.sim + np.where(x.sim_lim > 0, L.MAKER, L.TAKER + slip)
        def ci(v, k): m = v.groupby(k).mean(); return f"{v.mean() * 1e4:5.1f} +-{m.std() / len(m) ** .5 * 1e4:4.1f}"
        print("Binance's own turnover | coin-days, traded that day $M | tick, half the spread, bps | last trade before, s | at market | limit, last in the queue (filled) | first in the queue (filled) | the simulator's minutes, same orders (filled), as charged in the tests")
        for g, y in x.groupby("group"): lo, hi = GROUPS[int(g)]; c = lambda n: y[n].clip(-.03, .03); print(f"${lo / 1e6:g}M to ${hi / 1e6:g}M | {y.day.nunique()}, {y.groupby('day').usd.first().median() / 1e6:.2f} | {y.tick.median() * 1e4:.1f}, {y.half.median() * 1e4:.1f} | {y.age.median():.0f} | {ci(c('market'), y.day)} | {ci(c('last'), y.day)} ({y.last_lim.mean():.0%}) | {ci(c('first'), y.day)} ({y.first_lim.mean():.0%}) | {ci(c('simcost').dropna(), y.day)} ({y.sim_lim.mean():.0%})")
        x.to_pickle("/dev/shm/e5.pkl")
