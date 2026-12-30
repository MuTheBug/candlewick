# 0.30.0 at Max, charged as Bybit charges (zone_fees_030.py): who earns it? The share of the dear zone's coins, and what is left without them and with coins over $10M a day only. For information: nothing is chosen by it
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, limits as L, rounds.k13 as K13, rounds.k2 as K2, rounds.d1 as D1, rounds.z41 as Z41, rounds.a3 as A3, rounds.k10 as K; from multiprocessing import get_context
t0=time.time(); Z=np.load("/dev/shm/fr_zone.npz")["Z"]; X,p=K13.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); old=K2.costs(3,57,1)["cost"][0]; new=np.load("/dev/shm/fr_c30_zone.npz")["cost"]; P=[x.copy().astype(float) for x in X["P"]["limit"]]
for c,q in zip(P,(0,1)): e=new[q][:,Z]-old[q][:,Z]; n=min(len(e),len(c)); c[:n,Z]+=np.where(np.isfinite(e[:n]),e[:n],3.6e-4)
extra=np.where(Z,3.6e-4,.8e-4); X["P"]["real"]=tuple(c+extra for c in P); W0,_=pd.read_pickle("/dev/shm/fr_30.pkl"); kw={**Z41.FROZEN["set"],**K13.LEVEL["Max"],"kap":K.FROZEN["kap"]}
def one(w):
    if w=="as it is": W=W0["Max"]
    elif w=="without the zone's coins": q=p.copy(); q[:,Z]=np.nan; W=np.nan_to_num(A3.trade({**X,"G":{**G,"U":G["U"]&~Z}},q,**kw)).astype(np.float32)
    else: W=np.nan_to_num(A3.trade(X,p,**{**kw,"least":1e7})).astype(np.float32)
    h,n,g=D1.small(X,W,2.,200.,X["A"],X["B"],costs="real",even=.5); d=(1+pd.Series(h).astype(float)).resample("D").prod()-1; d=d["2025":"2026-11-30"]; s=f"$200 at Max, {w}: {D1.month(d):+.1%} a month (2025 {D1.month(d['2025']):+.1%}, 2026 {D1.month(d['2026']):+.1%}, Jun-Nov 2026 {D1.month(d['2026-06':]):+.1%}), Sharpe {D1.sharpe(d):.2f}, fall {D1.fall(d):.0%}"
    if w=="as it is":
        net,_,pos=Z41.held(G,W,*X["P"]["real"]); Q=L.run(G,W,*X["P"]["real"],.2,1)[2]; each=pos*np.nan_to_num(G["r"]-G["pay"])-np.where(Q>0,Q*X["P"]["real"][0],-Q*X["P"]["real"][1]); thin=np.nan_to_num(G["adv"])<1e7
        for n,k in (("2025",T.year==2025),("2026",(T.year==2026)&(T<"2026-12-01")),("Jun-Nov 2026",(T>="2026-06-01")&(T<"2026-12-01"))): a=np.abs(Q[k]); s+=f"\n   {n}: the zone's coins {a[:,Z].sum()/a.sum():.0%} of what is traded, {each[k][:,Z].sum()/each[k].sum():.0%} of the profit | coins under $10M a day {a[thin[k]].sum()/a.sum():.0%} and {each[k][thin[k]].sum()/each[k].sum():.0%} | longs {np.where(pos[k]>0,each[k],0).sum()/each[k].sum():.0%} of the profit"
    return s
with get_context("fork").Pool(2) as Q:
    for s in Q.imap(one,["as it is","without the zone's coins","coins over $10M a day"]): print(s,flush=True)
print(round(time.time()-t0),"s")
