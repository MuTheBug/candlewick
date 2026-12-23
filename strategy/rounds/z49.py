# fifteenth search: buying sudden drops. In every hour a buy order waits k usual hourly moves below the price of minute 2 for every coin; if the price goes 2 bps through it, it is done, a short in Bitcoin (beta) hedges it the minute after at market, and both are closed after H hours at the usual cost. Every order the same size. 2021-07..2024-12.
# usage: UNI=all z49.py old|new
import os, sys, time; os.environ.setdefault("UNI", "all"); NEW = len(sys.argv) > 1 and sys.argv[1] == "new"; os.environ["DATA"] = "data/new" if NEW else "data"
import numpy as np, pandas as pd, numba as nb, limits as L, engine2 as E2, second_trade as ST
A, B, END = ("2024-01-01", "2025-01-01", "2026-12-22") if NEW else ("2021-07-01", "2024-01-01", "2024-01-01"); KS = np.array([1., 1.5, 2., 2.5, 3., 4., 6.]); TH = 2e-4
def minutes(s, t0, n, months):      # [minutes since the first month], 3: one long row for a coin
    o = np.full((n, 3), np.nan, np.float32)
    for m in months:
        f = f"{L.HOME}/lim/{s}_{m}.npz"
        if os.path.exists(f): x = np.load(f)["x"].reshape(-1, 3); a = int((m.start_time - t0).total_seconds() // 60); o[a:a + len(x)] = x[: n - a]
    return o
@nb.njit(cache=True)
def dips(x, btc, sg, be, ks, th, hold, out, first=2):      # x, btc [minute, 3]; sg, be [hour]; out [hour, k, 4]: done, return from the order's price to `hold` hours on, the same for beta x Bitcoin from the minute after, the minute
    H = len(sg)
    for h in range(H - hold - 1):
        p0 = x[60 * h + first - 1, 2]; q = x[60 * (h + hold) + first - 1, 2] if hold else x[60 * h + 59, 2]; bq = btc[60 * (h + hold) + first - 1, 2]
        if not (p0 == p0 and q == q and sg[h] == sg[h]): continue
        k = 0
        for i in range(len(ks)): out[h, i, 0] = 0.
        for m in range(60 * h + first, 60 * h + 60):
            y = x[m, 1]
            while k < len(ks) and y == y and y <= p0 * (1 - ks[k] * sg[h]) * (1 - th): b0 = btc[m, 2]; out[h, k, 0] = 1.; out[h, k, 1] = q / (p0 * (1 - ks[k] * sg[h])) - 1; out[h, k, 2] = be[h] * (bq / b0 - 1) if b0 == b0 and bq == bq else 0.; out[h, k, 3] = m - 60 * h; k += 1
if __name__ == "__main__":
    t0 = time.time(); G = ST.grid(END); T0 = pd.Timestamp(A); M = pd.period_range(A, pd.Timestamp(B) - pd.Timedelta(days=1), freq="M"); H = int((pd.Timestamp(B) - T0).total_seconds() // 3600); r0 = int((T0 - E2.T0).total_seconds() // 3600) - 1; btc = minutes("BTCUSDT", T0, H * 60, M); hs = (1, 4, 12); K = len(KS); P = np.zeros((len(hs), K, H, 3)); out = {}
    for i, s in enumerate(G["syms"]):
        if s == "BTCUSDT": continue
        u = np.zeros(H, bool); r = r0 + np.arange(H); k = r < G["n"]; u[k] = G["U"][r[k], i] & (G["adv"][r[k], i] >= 1e6)
        if not u.any(): continue
        x = minutes(s, T0, H * 60, M); sg = np.full(H, np.nan); sg[u] = G["vol"][r[u], i] / 24 ** .5; be = np.nan_to_num(G["beta"][np.clip(r, 0, G["n"] - 1), i], nan=1.); ex = np.full(H, 1e-3); ex[k] = G["cost"][r[k], i]
        for j, h in enumerate(hs):
            o = np.zeros((H, K, 4)); dips(x, btc, sg, be, KS, TH, h, o); d = o[..., 0] > 0; c = L.MAKER + ex[:, None] + np.abs(be)[:, None] * 2 * 5.8e-4; P[j, ..., 0] += d.T; P[j, ..., 1] += np.where(d, o[..., 1] - L.MAKER - ex[:, None], 0.).T; P[j, ..., 2] += np.where(d, o[..., 1] - o[..., 2] - c, 0.).T
    day = np.arange(H) // 24; yr = pd.DatetimeIndex(T0 + pd.to_timedelta(np.arange(H), unit="h")).year; print("read", round(time.time() - t0), "s")
    for j, h in enumerate(hs):
        for i, k in enumerate(KS):
            n, a, b = P[j, i].T; o = []
            for y in sorted(set(yr)): w = yr == y; o.append(f"{y}: {n[w].sum() / (w.sum() / 24):.0f} a day, {a[w].sum() / max(n[w].sum(), 1) * 1e4:+.0f} / hedged {b[w].sum() / max(n[w].sum(), 1) * 1e4:+.0f} bps")
            d = np.bincount(day, b); print(f"hold {h:2d} h, {k:g} moves below: " + " | ".join(o) + f" | hedged, by day: Sharpe {d.mean() / d.std() * 365 ** .5:.1f}, worst day {d.min():+.2f}, mean {d.mean():+.4f} of one order's size", flush=True)
    np.save(f"{L.HOME}/z49_{'new' if NEW else 'old'}.npy", P); print(round(time.time() - t0), "s")
