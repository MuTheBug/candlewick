# fifteenth search: orders that wait. A limit order rests k usual hourly moves away from the price two minutes after the hour, until the hour ends; it is done if the price goes 2 bps through it. What is it worth at the next hour's price, after the maker fee?
# For every coin and hour, 2021-07..2024-12. usage: UNI=all z48.py old|new
import os, sys, time; os.environ.setdefault("UNI", "all"); NEW = len(sys.argv) > 1 and sys.argv[1] == "new"; os.environ["DATA"] = "data/new" if NEW else "data"
import numpy as np, pandas as pd, numba as nb, limits as L, engine2 as E2, second_trade as ST
A, B, END = ("2024-01-01", "2025-01-01", "2026-12-22") if NEW else ("2021-07-01", "2024-01-01", "2024-01-01"); KS = np.array([.25, .5, .75, 1., 1.5, 2., 3., 4.]); TH = 2e-4
@nb.njit(cache=True)
def rest(X, sg, ks, th, out, first=2):      # X [block, 240, 3]: high, low, close; sg [block, 4]: usual hourly move; out [block, 4, 2 sides, k, 3]: done (0/1), worth at the next hour's price against the order's, minutes waited
    n = len(X)
    for b in range(n):
        for h in range(4):
            p0 = X[b, 60 * h + first - 1, 2]; s = sg[b, h]
            if not (p0 == p0 and s == s): continue
            q = X[b, 60 * (h + 1) + first - 1, 2] if h < 3 else (X[b + 1, first - 1, 2] if b + 1 < n else np.nan)
            if not q == q: continue
            lo = np.inf; hi = 0.; kb = 0; ka = 0
            for i in range(len(ks)): out[b, h, 0, i, 0] = 0.; out[b, h, 1, i, 0] = 0.
            for m in range(60 * h + first, 60 * h + 60):
                y = X[b, m, 1]; z = X[b, m, 0]
                while kb < len(ks) and y == y and y <= p0 * (1 - ks[kb] * s) * (1 - th): out[b, h, 0, kb, 0] = 1.; out[b, h, 0, kb, 1] = q / (p0 * (1 - ks[kb] * s)) - 1; out[b, h, 0, kb, 2] = m - 60 * h; kb += 1
                while ka < len(ks) and z == z and z >= p0 * (1 + ks[ka] * s) * (1 + th): out[b, h, 1, ka, 0] = 1.; out[b, h, 1, ka, 1] = 1 - q / (p0 * (1 + ks[ka] * s)); out[b, h, 1, ka, 2] = m - 60 * h; ka += 1
if __name__ == "__main__":
    t0 = time.time(); G = ST.grid(END); a, b = (int(np.searchsorted(G["t"], pd.Timestamp(x))) for x in (A, B)); S = {}
    for m in pd.period_range(A, pd.Timestamp(B) - pd.Timedelta(days=1), freq="M"):
        r0 = int((m.start_time - E2.T0).total_seconds() // 3600) - 1
        for i, s in enumerate(G["syms"]):
            f = f"{L.HOME}/lim/{s}_{m}.npz"
            if not os.path.exists(f): continue
            X = np.load(f)["x"].astype(np.float64); n = len(X); r = r0 + np.arange(4 * n); ok = (r >= a) & (r < min(b, G["n"])); u = np.zeros(4 * n, bool); u[ok] = G["U"][r[ok], i] & (G["adv"][r[ok], i] >= 1e6); v = np.full(4 * n, np.nan); v[u] = G["vol"][r[u], i] / 24 ** .5
            if not u.any(): continue
            o = np.full((n, 4, 2, len(KS), 3), np.nan); rest(X, v.reshape(n, 4), KS, TH, o); o = o.reshape(4 * n, 2, len(KS), 3); adv = G["adv"][np.clip(r, 0, G["n"] - 1), i]; bk = np.digitize(adv, [3e6, 1e7, 5e7])
            for g in range(4):
                w = u & (bk == g)
                if w.any(): x = o[w]; e = S.setdefault((m.year, g), np.zeros((2, len(KS), 5))); d = np.nan_to_num(x[..., 0]); y = np.where(d > 0, np.nan_to_num(x[..., 1]) - L.MAKER, 0.); y = np.clip(y, -.3, .3); e[..., 0] += np.isfinite(x[..., 0]).sum(0); e[..., 1] += d.sum(0); e[..., 2] += y.sum(0); e[..., 3] += (y * y).sum(0); e[..., 4] += np.nan_to_num(x[..., 2] * d).sum(0)
    print("read", round(time.time() - t0), "s"); N = {0: "$1-3M", 1: "$3-10M", 2: "$10-50M", 3: "over $50M"}
    for y in sorted({k[0] for k in S}):
        for g in range(4):
            e = S.get((y, g))
            if e is None: continue
            print(y, f"{N[g]:10s}", " | ".join(f"{KS[i]:g}: done {e[:, i, 1].sum() / e[:, i, 0].sum():.0%}, buys {e[0, i, 2] / e[0, i, 1] * 1e4:+.1f} sells {e[1, i, 2] / e[1, i, 1] * 1e4:+.1f} bps" for i in range(len(KS))), flush=True)
    print(round(time.time() - t0), "s")
