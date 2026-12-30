# 0.30.0 exactly as the app trades it, charged what Bybit really asks: the dear zone's double fees and what the zone's coins cost more on Bybit's own trades (rounds: k12, 725 orders: 10.5 against 6.9 bps), the others +.8 bps
import sys; sys.argv=["x","none"]
import time, json, pickle, numpy as np, pandas as pd, limits as L, rounds.k13 as K13, rounds.k2 as K2, rounds.d1 as D1, rounds.z33 as Z33, rounds.a6 as A6; from multiprocessing import get_context
t0=time.time(); f="/dev/shm/fr_c30_zone.npz"; z=np.load("/dev/shm/fr_zone.npz"); Z=z["Z"]; X,p=K13.load(3); G=X["G"]; say=lambda *a: print(*a,round(time.time()-t0),"s",flush=True); say("loaded")
import os
if not os.path.exists(f):      # the same orders with the zone's fees (only its coins)
    Y=Z33.load(3); H={**Y["G"],"cost":Y["G"]["cost"]+5.5e-4,"syms":np.array([s if q else "-" for s,q in zip(Y["G"]["syms"],Z)])}; Z33._X[3]={**Y,"G":H}; L.MAKER,L.TAKER=4e-4,11e-4; pf,C=A6.make([57],first=1,last=15,procs=2,stretches=(3,))[3]; np.savez(f,cost=C[0,:,:,0]); L.MAKER,L.TAKER=2e-4,5.5e-4; del Z33._X[3],Y,H; say("zone's orders")
old=K2.costs(3,57,1)["cost"][0]; new=np.load(f)["cost"]; u=(G["U"]&np.isfinite(G["pf"]))[:, Z]; b,s=(x.copy().astype(float) for x in X["P"]["limit"]); d=[]      # dearer by: from the two remakes, hour by hour (rows of the full hour before, as in X)
for i,(c,q) in enumerate(((b,0),(s,1))):
    e=new[q][:,Z]-old[q][:,Z]; n=min(len(e),len(c)); e=np.where(np.isfinite(e[:n]),e[:n],3.6e-4); c[:n,Z]+=e; d.append(e[u[:n]].mean()*1e4)
print("zone orders dearer by",np.round(d,2),"bps for the fees"); extra=np.where(Z,3.6e-4,.8e-4); X["P"]={"limit":X["P"]["limit"],"all +1.1":tuple(x+1.1e-4 for x in X["P"]["limit"]),"as Bybit charges":(b+extra,s+extra)}; K13._X,K13._p=X,p
def few(j): l,m,c=j; return j,D1.small(X,W[l],K13.CAPS[l],m,X["A"],X["B"],costs=c,**(dict(even=.5) if m<=500 and l!="Normal" else {}))[0]
with get_context("fork").Pool(2) as Q: W=dict(Q.imap_unordered(K13.book,["Normal","Max","Extreme"],chunksize=1))
say("books"); mo=lambda d: d.resample("MS").apply(lambda x:(1+x).prod()-1); R={}
with get_context("fork").Pool(3) as Q:
    for (l,m,c),h in Q.imap(few,[(l,m,c) for l in ("Normal","Max","Extreme") for m in (100.,200.) for c in ("all +1.1","as Bybit charges")]):
        d=(1+pd.Series(h).astype(float)).resample("D").prod()-1; d=d["2025":"2026-11-30"]; R[l,m,c]=d; q=mo(d); print(f"{l:8s}${m:.0f} {c:18s} {D1.month(d):+.1%} a month (2025 {D1.month(d['2025']):+.1%}, 2026 {D1.month(d['2026']):+.1%}, Jun-Nov 2026 {D1.month(d['2026-06':]):+.1%}), Sharpe {D1.sharpe(d):.2f}, fall {D1.fall(d):.0%}, worst day {d.min():.0%}, worst month {q.min():+.0%}, months won {(q>0).sum()} of {len(q)} | 2026: "+" ".join(f"{x*100:+.0f}" for x in q["2026"]),flush=True)
pd.to_pickle((W,R),"/dev/shm/fr_30.pkl"); say("done")
