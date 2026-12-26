import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); import rh
def run(min_dvol=5e6, ivl=15, svol=30, lbs=(7,14,28,56), top=8, k=2.5):
    d = rh.load(min_dvol=min_dvol); c, ret, elig = d["c"], d["ret"], d["elig"]
    v = ret.rolling(svol, min_periods=svol // 2).std()
    sig = sum(np.tanh(k * c.pct_change(L) / (v * np.sqrt(L))) for L in lbs) / len(lbs)
    w = rh.normalize((sig * rh.inv_vol(ret, ivl)).where(elig, 0.0))
    W = rh.concentrate(rh.ema_ens(w, (3, 5, 8)), top).fillna(0.0)
    W = rh.vol_target(W, d, 0.40) * 2.0
    g = W.abs().sum(1); W = W.mul((3.0 / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
    n, _ = rh.simulate(W, d); return n
def sh(net, lo, hi):
    x = net[(net.index >= pd.Timestamp(lo, tz="UTC")) & (net.index <= pd.Timestamp(hi, tz="UTC"))]
    return x.mean() / x.std() * np.sqrt(365)
def pr(nm, n): print(f"{nm:<22} 20-21 {sh(n,'2020-04-03','2021-12-31'):5.2f} 22-24 {sh(n,'2022-01-01','2024-12-31'):5.2f} 23-24 {sh(n,'2023-01-01','2024-12-31'):5.2f}", flush=True)
pr("base", run())
for m in [2e6, 10e6, 20e6, 50e6]: pr(f"min vol ${m/1e6:.0f}M", run(min_dvol=m))
print("inverse-vol window x strength-vol window, 22-24 Sharpe")
print("       " + "".join(f"svol{s:>4}" for s in [20, 30, 45, 60]))
for ivl in [7, 10, 15, 20, 30]:
    print(f"ivl{ivl:>3} " + "".join(f"{sh(run(ivl=ivl, svol=s),'2022-01-01','2024-12-31'):8.2f}" for s in [20, 30, 45, 60]), flush=True)
