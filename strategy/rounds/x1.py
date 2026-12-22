# tenth search, building: the engine's own trades on minute candles, 60 random days of 2022-2023. How far has the price gone the trade's way after m minutes, and what would a resting order have paid?
import numpy as np, pandas as pd, relearn as RL, minutes as MN
import rounds.v3 as V3, rounds.v4 as V4
from rounds.v5 import data
from rounds.v7 import mixed
def trades(p, Z, G, a, b):
    s = V4.M.sim(G, V4.run(p, Z, 1.5, 0.)); H = s["W"]; cur = np.vstack([np.zeros((1, H.shape[1])), H[:-1] * (1 + G["r"][:-1]) / (1 + s["net"][:-1])[:, None]]); d = H - cur; d[~G["tradable"]] = 0; k = (G["t"] >= a) & (G["t"] < b); t, c = np.nonzero((np.abs(d) > 1e-5) & k[:, None]); return pd.DataFrame(dict(t=G["t"][t], sym=np.array(G["syms"])[c], d=d[t, c], vol=G["vol"].values[t, c], adv=G["adv"][t, c], ref=G["c"][t, c]))
def paths(q):      # minute closes, highs and lows of the 60 minutes after each decision, over the price at the decision
    n = MN.many(sorted({(s, str(t.date())) for s, t in zip(q.sym, q.t)})); C = np.full((len(q), 3, 60), np.nan)
    for i, (s, t, ref) in enumerate(zip(q.sym, q.t, q.ref)):
        m = n.get((s, str(t.date())))
        if m is None: continue
        j = np.searchsorted(m.t.values, t.value // 10 ** 6); x = m.iloc[j:j + 60]
        if len(x) == 60 and x.t.iloc[0] == t.value // 10 ** 6: C[i] = np.stack([x.c.values, x.h.values, x.l.values]) / ref - 1
    return C
def report(q, C):
    ok = np.isfinite(C).all((1, 2)) & (np.abs(C[:, 0]).max(1) < .5); q, C = q[ok], C[ok]; s, w = np.sign(q.d.values), np.abs(q.d.values); w = w / w.sum(); bp = lambda x: 1e4 * (w * x).sum(); print(f"{len(q)} trades in {q.t.dt.date.nunique()} days; weighted by size, in bps of the trade; + is against us")
    print("market order after m minutes, price against the one decided on:", " ".join(f"{m}m {bp(s * C[:, 0, m - 1]):+.1f}" for m in (1, 2, 5, 10, 20, 30, 45, 60)), f"| noise +-{1e4 * np.sqrt((w ** 2 * (C[:, 0, 59]) ** 2).sum()):.1f} at 60m")
    for start in (1, 5):
        for wait in (10, 30, 55):
            for thr in (0., 2e-4, 5e-4):      # rests at the price of minute `start`; filled when the price goes `thr` beyond it; else a market order at the end
                L = C[:, 0, start - 1]; seg = slice(start, start + wait if start + wait <= 60 else 60); hit = np.where(s > 0, C[:, 2, seg].min(1) < L - thr, C[:, 1, seg].max(1) > L + thr); end = C[:, 0, min(start + wait, 60) - 1]; px = np.where(hit, L, end); fee = np.where(hit, 2., 5.5); half = np.where(hit, 0., 1.)
                print(f"  rests from minute {start}, {wait} min, needs {1e4 * thr:.0f} bps beyond: filled {(w * hit).sum():.0%}, price {bp(s * px):+.1f}, fee {(w * fee).sum():.1f}, all {bp(s * px) + (w * fee).sum():+.1f} (+ slippage on {(w * half).sum():.0%}) | market order at minute {start}: {bp(s * L) + 5.5:+.1f} (+ slippage on all)")
if __name__ == "__main__":
    Z = data("2024-01-01"); Z.pop("X"); G = V3.grid("2024-01-01"); q = trades(mixed(), Z, G, "2022-01-01", "2023-12-30"); days = np.random.default_rng(0).choice(np.unique(q.t.dt.date), 60, replace=False); q = q[q.t.dt.date.isin(set(days))].reset_index(drop=True); print(len(q), "trades,", len({(s, t.date()) for s, t in zip(q.sym, q.t)}), "coin-days"); C = paths(q); np.save(f"{RL.D}/x1_paths.npy", C); q.to_pickle(f"{RL.D}/x1_trades.pkl"); report(q, C)
