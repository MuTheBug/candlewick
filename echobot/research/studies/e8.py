import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); import rh
d = rh.load(min_dvol=20e6); c, ret, elig = d["c"], d["ret"], d["elig"]
def sig_(lbs=(7,14,28,56), k=2.5, svol=30):
    v = ret.rolling(svol, min_periods=svol // 2).std()
    return sum(np.tanh(k * c.pct_change(L) / (v * np.sqrt(L))) for L in lbs) / len(lbs)
S = sig_()
def bk(iv, top, S=S):
    w = rh.normalize((S * iv).where(elig, 0.0))
    return rh.concentrate(rh.ema_ens(w, (3, 5, 8)), top).fillna(0.0)
def fin(W):
    W = rh.vol_target(W, d, 0.40) * 2.0
    g = W.abs().sum(1); W = W.mul((3.0 / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
    n, t = rh.simulate(W, d); return n
def sh(net, lo, hi):
    x = net[(net.index >= pd.Timestamp(lo, tz="UTC")) & (net.index <= pd.Timestamp(hi, tz="UTC"))]
    return x.mean() / x.std() * np.sqrt(365)
def pr(nm, W):
    n = fin(W); print(f"{nm:<40} 20-21 {sh(n,'2020-04-03','2021-12-31'):5.2f} 22-24 {sh(n,'2022-01-01','2024-12-31'):5.2f} 23-24 {sh(n,'2023-01-01','2024-12-31'):5.2f}", flush=True)
IV = {L: rh.inv_vol(ret, L) for L in [7, 10, 15, 20, 30, 45]}
pr("ivl15 top8", bk(IV[15], 8))
ivm = sum(IV[L] for L in [10, 15, 20, 30]) / 4
pr("mean inv-vol(10,15,20,30) top8", bk(ivm, 8))
pr("vol from 10..30 pooled", bk(1.0 / sum(ret.rolling(L, min_periods=L//2).std() for L in [10,15,20,30]).div(4), 8))
pr("ensemble books ivl 10,15,20,30 top8", sum(bk(IV[L], 8) for L in [10, 15, 20, 30]) / 4)
pr("ensemble books ivl x top(5,8,12)", sum(bk(IV[L], t) for L in [10, 15, 20, 30] for t in [5, 8, 12]) / 12)
pr("no inverse-vol (signal only) top8", bk(elig.astype(float), 8))
ewv = 1.0 / ret.ewm(span=20, min_periods=10).std().replace(0, np.nan)
pr("EWMA vol span20 top8", bk(ewv, 8))
pr("EWMA vol span20 top8 ens lookbacks", sum(bk(ewv, 8, sig_(lb)) for lb in [(5,10,20,40),(7,14,28,56),(10,20,40,80)]) / 3)
