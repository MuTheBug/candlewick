import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); sys.path.insert(0, sys.argv[1] + "/../lib"); import rh, echo
d = rh.load(min_dvol=20e6); c, ret, elig = d["c"], d["ret"], d["elig"]
v = ret.rolling(30, min_periods=15).std()
S = sum(np.tanh(2.5 * c.pct_change(L) / (v * np.sqrt(L))) for L in (7, 14, 28, 56)) / 4
ivm = sum(rh.inv_vol(ret, L) for L in [10, 15, 20, 30]) / 4
T = rh.concentrate(rh.ema_ens(rh.normalize((S * ivm).where(elig, 0.0)), (3, 5, 8)), 8).fillna(0.0)
ls = rh.load_ls(list(c.columns), c.index)
C = echo.positioning_sleeve(c, ret, elig, ls, fade=True, lag=1, beta_window=60, cap=0.10).fillna(0.0)
C20 = rh.concentrate(C, 20).fillna(0.0)
def fin(W):
    W = rh.vol_target(W, d, 0.40) * 2.0
    g = W.abs().sum(1); return W.mul((3.0 / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
def sh(net, lo, hi):
    x = net[(net.index >= pd.Timestamp(lo, tz="UTC")) & (net.index <= pd.Timestamp(hi, tz="UTC"))]
    return x.mean() / x.std() * np.sqrt(365)
VT, VC, VC20 = rh.vol_target(T, d), rh.vol_target(C, d), rh.vol_target(C20, d)
for nm, W in [("T", VT), ("T .8 C .2", .8*VT+.2*VC), ("T .7 C .3", .7*VT+.3*VC), ("T .6 C .4", .6*VT+.4*VC), ("T .7 C(top20) .3", .7*VT+.3*VC20)]:
    n, t = rh.simulate(fin(W), d)
    W2 = fin(W); npos = (W2.abs() > 1e-4).sum(1)
    print(f"{nm:<20} 20-21 {sh(n,'2020-04-03','2021-12-31'):5.2f} 22-24 {sh(n,'2022-01-01','2024-12-31'):5.2f} 23-24 {sh(n,'2023-01-01','2024-12-31'):5.2f} positions {npos[npos>0].median():.0f}", flush=True)
