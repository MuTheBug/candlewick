# does the price really fall by the funding right after the full hour, as he says? Minute prices around the fundings of 90 coins drawn by lot in each of four months
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, rounds.a1 as A
t0=time.time(); z=np.load("/dev/shm/fr2_G.npz"); T=pd.DatetimeIndex(z["t"]); S=[str(s) for s in z["syms"]]; f=z["fund"]; U=z["U"]; rng=np.random.default_rng(3); o=[]
for i,m in [(i,m) for m in ("2025-09","2026-03","2026-07","2026-10") for i in rng.choice(np.where(U[np.searchsorted(T,pd.Timestamp(m+"-15"))])[0],90,replace=False)]:
    q=A.minutes(S[i],m)
    if q is None: continue
    c=pd.Series(q[0][:,2]).ffill(limit=30).values.astype(float); H=len(c)//60; k=int((pd.Timestamp(m+"-01")-T[0]).total_seconds()//3600); h=np.arange(1,H-1)      # minute h*60 is the first one after the full hour h
    for v,x in zip(f[k+h,i],h*60):
        if v!=0 and np.isfinite(c[x-3]) and c[x-3]>0: o.append((v,c[x-1]/c[x-3]-1,c[x]/c[x-1]-1,c[x+4]/c[x-1]-1,c[x+14]/c[x-1]-1))
O=pd.DataFrame(o,columns="fund before after1 after5 after15".split())*1e4; print(len(O),"fundings",round(time.time()-t0),"s")
for a,b in ((-1e9,-50),(-50,-20),(-20,-5),(-5,-1),(-1,1),(1,5),(5,20),(20,1e9)):
    x=O[(O.fund>=a)&(O.fund<b)]
    if len(x)>20: print(f"funding {a:>6g} to {b:>5g} bps: {len(x):6d} | rate {x.fund.mean():+7.1f} | price: minute 57 to the hour {x.before.mean():+6.1f}, first minute after {x.after1.mean():+6.1f} +-{x.after1.std()/len(x)**.5:.1f}, 5 minutes {x.after5.mean():+6.1f} +-{x.after5.std()/len(x)**.5:.1f}, 15 minutes {x.after15.mean():+6.1f} +-{x.after15.std()/len(x)**.5:.1f}")
