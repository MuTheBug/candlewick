import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); import rh
d = rh.load(); c, ret, elig = d["c"], d["ret"], d["elig"]
vol30 = ret.rolling(30, min_periods=15).std()
cache = {}
def strength(L, k=2.0):
    if (L, k) not in cache: cache[(L, k)] = np.tanh(k * c.pct_change(L) / (vol30 * np.sqrt(L)))
    return cache[(L, k)]
def book(lbs, top, spans=(3, 5, 8), k=2.0, ivl=15):
    sig = sum(strength(L, k) for L in lbs) / len(lbs)
    w = rh.normalize((sig * rh.inv_vol(ret, ivl)).where(elig, 0.0))
    return rh.concentrate(rh.ema_ens(w, spans), top)
def lev(W, tv=0.40, x=2.0):
    W = rh.vol_target(W, d, tv) * x
    g = W.abs().sum(1); return W.mul((3.0 / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
def sh(net, lo, hi):
    x = net[(net.index >= pd.Timestamp(lo, tz="UTC")) & (net.index <= pd.Timestamp(hi, tz="UTC"))]
    return x.mean() / x.std() * np.sqrt(365)
speeds = {"3-24": (3, 6, 12, 24), "5-40": (5, 10, 20, 40), "7-56": (7, 14, 28, 56), "10-80": (10, 20, 40, 80), "15-90": (15, 30, 60, 90)}
print("Sharpe 2020-04..2021 | 2022-2024   (spans 3,5,8; k=2)")
print("speed   " + "".join(f"{'top '+str(t):>16}" for t in [3, 5, 8, 10, 15]))
for nm, lbs in speeds.items():
    row = f"{nm:<8}"
    for top in [3, 5, 8, 10, 15]:
        net, _ = rh.simulate(lev(book(lbs, top)), d)
        row += f"   {sh(net,'2020-04-03','2021-12-31'):5.2f} | {sh(net,'2022-01-01','2024-12-31'):4.2f}"
    print(row, flush=True)
