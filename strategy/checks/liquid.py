# his changes: only liquid coins, only 10-20 positions, leverage 2x to 4x. 0.29.0's machine with $200 and with a large account; order costs as measured on Bybit's own trades and the dear zone's double fees. For information: nothing is chosen by it.
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, rounds.b1 as B1, rounds.a3 as A3, rounds.d1 as D1, rounds.k10 as K, rounds.z41 as Z41; from multiprocessing import get_context
t0=time.time(); X,p=B1.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); z=np.load("/dev/shm/fr_zone.npz"); Z=z["Z"]; extra=np.where(Z,3.6e-4,.8e-4); X["P"]["real"]=(z["nb"].astype(float)+extra,z["ns"].astype(float)+extra)
LEVEL={"Normal":dict(target=.4,mg=5,wide=.25,short=.05),**K.LEVEL}; CAP={"Normal":1.,"Max":2.}
WAYS={"as it is":{},"over $10M a day":dict(least=1e7),"over $20M a day":dict(least=2e7),"the 40 most traded":dict(top=40),"the 20 most traded":dict(top=20)}
def one(j):
    l,w=j
    if w.startswith("best"):      # as it is, but only the 10 largest longs and 10 largest shorts are kept, grown to the same size
        W=np.nan_to_num(A3.trade(X,p,**{**Z41.FROZEN["set"],**LEVEL[l]})); V=np.zeros_like(W)
        for s in (1,-1): a=np.where(W*s>0,np.abs(W),0.); r=np.argsort(np.argsort(-a,1),1)<10; b=np.where(r,a,0.); cap=(.25 if s>0 else .10)*CAP[l]; b=np.minimum(b*(a.sum(1)/np.maximum(b.sum(1),1e-9))[:,None],cap); V+=s*b
        W=V.astype(np.float32)
    else: W=np.nan_to_num(A3.trade(X,p,**{**Z41.FROZEN["set"],**LEVEL[l],**WAYS[w]})).astype(np.float32)
    o=[]
    net,_,pos=Z41.held(G,W,*X["P"]["real"]); k=(T>=X["A"])&(T<X["B"])
    h,n,g=D1.small(X,W,CAP[l],200.,X["A"],X["B"],costs="real",**(dict(even=.5) if l!="Normal" else {}))
    def say(h): d=(1+pd.Series(h).astype(float)).resample("D").prod()-1; d=d["2025":"2026-11-30"]; return f"{D1.month(d):+.1%} a month (2025 {D1.month(d['2025']):+.1%}, 2026 {D1.month(d['2026']):+.1%}, Jun-Nov 2026 {D1.month(d['2026-06':]):+.1%}), Sharpe {D1.sharpe(d):.2f}, fall {D1.fall(d):.0%}"
    return j,"large: "+say(pd.Series(net[k],T[k]))+f", {(np.abs(pos[k])>1e-4).sum(1).mean():.0f} positions, {np.abs(pos[k]).sum(1).mean():.1f}x","$200: "+say(h)+f", {n[0]:.0f} positions, {g.mean():.1f}x, trades {n[2]:.1f}x a day"
with get_context("fork").Pool(2) as Q:
    for (l,w),a,b in Q.imap(one,[(l,w) for w in list(WAYS)+["best 10 longs and 10 shorts"] for l in ("Normal","Max")]): print(f"{l:7s}{w:28s}{a}\n{'':35s}{b}",flush=True)
print(round(time.time()-t0),"s")
