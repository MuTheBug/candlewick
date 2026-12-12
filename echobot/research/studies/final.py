# Frozen v2 candidate. OOS (2025-2026) shown once here.
import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); import rh
d = rh.load(min_dvol=20e6); c, ret, elig = d["c"], d["ret"], d["elig"]
v = ret.rolling(30, min_periods=15).std()
S = sum(np.tanh(2.5 * c.pct_change(L) / (v * np.sqrt(L))) for L in (7, 14, 28, 56)) / 4
ivm = sum(rh.inv_vol(ret, L) for L in [10, 15, 20, 30]) / 4
T = rh.concentrate(rh.ema_ens(rh.normalize((S * ivm).where(elig, 0.0)), (3, 5, 8)), 8).fillna(0.0)
def fin(tv=0.8, cap=3.0, scap=6.0):
    W = rh.vol_target(T, d, tv, cap=scap)
    g = W.abs().sum(1); return W.mul((cap / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
W = fin(); W.to_pickle(f"{sys.argv[1]}/../v2_W.pkl")
for cost in [4, 7, 15]:
    n, t = rh.simulate(W, d, cost_bps=cost)
    rh.report(n, f"v2 research style, {cost} bps", show_oos=True, years=(cost == 7))
    if cost == 7: n.to_pickle(f"{sys.argv[1]}/../v2_net.pkl")
n, _ = rh.simulate(W, d)
full = rh.stats(n[n.index >= pd.Timestamp("2020-04-03", tz="UTC")]); print("full period", {k: round(v_, 3) for k, v_ in full.items()})
for tv in [0.6, 1.0]:
    n2, _ = rh.simulate(fin(tv), d); rh.report(n2, f"v2 at {int(tv*100)}% target vol", show_oos=True)
# side split and long/short contribution OOS
Wp = W.shift(1).fillna(0.0); R = ret.reindex_like(W).fillna(0.0)
for side, m in [("longs", Wp > 0), ("shorts", Wp < 0)]:
    x = (Wp.where(m, 0) * R).sum(1); x = x[x.index > rh.IS_END]
    print(f"OOS gross P&L from {side}: {x.sum()*100:.0f}% (sum of daily)")
