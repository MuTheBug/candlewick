# how much dearer may a trade be? 0.30.0 with $200, charged as Bybit charges (zone_fees_030.py), and then some more on every trade. For information: nothing is chosen by it
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, limits as L, rounds.k13 as K13, rounds.k2 as K2, rounds.d1 as D1; from multiprocessing import get_context
t0=time.time(); Z=np.load("/dev/shm/fr_zone.npz")["Z"]; X,p=K13.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); old=K2.costs(3,57,1)["cost"][0]; new=np.load("/dev/shm/fr_c30_zone.npz")["cost"]; P=[x.copy().astype(float) for x in X["P"]["limit"]]
for c,q in zip(P,(0,1)): e=new[q][:,Z]-old[q][:,Z]; n=min(len(e),len(c)); c[:n,Z]+=np.where(np.isfinite(e[:n]),e[:n],3.6e-4)
extra=np.where(Z,3.6e-4,.8e-4); W0,_=pd.read_pickle("/dev/shm/fr_30.pkl"); base=tuple(c+extra for c in P)
def one(j):
    l,m=j; X["P"][f"m{m}"]=tuple(c+m*1e-4 for c in base); h,n,g=D1.small(X,W0[l],K13.CAPS[l],200.,X["A"],X["B"],costs=f"m{m}",**({} if l=="Normal" else dict(even=.5))); d=(1+pd.Series(h).astype(float)).resample("D").prod()-1; d=d["2025":"2026-11-30"]
    return f"{l:7s} {m:2d} bps more a trade: {D1.month(d):+.1%} a month (2025 {D1.month(d['2025']):+.1%}, 2026 {D1.month(d['2026']):+.1%}, Jun-Nov 2026 {D1.month(d['2026-06':]):+.1%}), Sharpe {D1.sharpe(d):.2f}, fall {D1.fall(d):.0%}"
with get_context("fork").Pool(3) as Q:
    for s in Q.imap(one,[(l,m) for l in ("Normal","Max","Extreme") for m in (0,4,8,10,15)]): print(s,flush=True)
print(round(time.time()-t0),"s")
