# where the profit of 0.30.0 with $200 comes from, funding put right: price, funding and costs apart, by side and by kind of coin. If the funding part is small, Bybit's other funding cannot take much away
import os, sys; sys.argv=["x","none"]; os.environ["FUND"]="new"      # the costs as they were for 0.30.0: the funding is put right here, not in rounds/k2.py
import time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.d1 as D1, checks.fund_time as F; from multiprocessing import get_context
def one(l): seen=[]; h,n,g=D1.small(X,W[l],K13.CAPS[l],200.,"2025-01-01","2026-12-01",look=seen,**(dict(even=.5) if l!="Normal" else {})); return l,np.stack(seen)/200.,np.asarray(h,float)
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; W=pd.read_pickle("/dev/shm/fr2_W.pkl"); Z=F.zone(G["syms"]); C=F.dear(X,Z); X["P"]={"limit":F.right(X,C)}; T=np.where((G["t"]>=pd.Timestamp("2025-01-01"))&(G["t"]<pd.Timestamp("2026-12-01")))[0]; t=pd.DatetimeIndex(G["t"][T]); late=np.load("/dev/shm/fr2_late.npz")["M"]; adv=np.nan_to_num(G["adv"][T]); r=G["r"][T].astype(float); pay=G["pay"][T].astype(float); thin=adv<1e7; groups={"zone":Z[None]&np.ones_like(thin),"others under $10M a day":~Z[None]&thin,"others":~Z[None]&~thin}
    with get_context("fork").Pool(2) as Q: R={x[0]:x[1:] for x in Q.imap(one,("Normal","Max"))}
    for l,(q,h) in R.items():
        d=q-np.vstack([np.zeros(q.shape[1]),q[:-1]*(1+r[:-1])/(1+h[:-1,None])]); d[np.abs(d)<1e-6]=0; first=[(late[u][T]==1)|(late[u][T]==2) for u in (0,1)]; there=q-np.where(d>0,~first[0],~first[1])*d; price=q*r; fund=-there*pay; cost=-np.where(d>0,d*C[0][T],-d*C[1][T]); all_=price+fund+cost; m=pd.Series(t).dt.to_period("M").nunique()
        for n,w in (("2025",t<"2026"),("2026",t>="2026-01-01"),("Jun-Nov 2026",t>="2026-06-01")):
            k=w[:,None]; months=len(set(t[w].to_period("M"))); s=lambda x,g=None: (x*(k if g is None else k&g)).sum()/months; print(f"{l} {n}: a month, in shares of the money put back every hour: {s(all_):+.1%} = price {s(price):+.1%}, funding {s(fund):+.1%}, costs {s(cost):+.1%} | longs {s(all_,q>0):+.1%}, shorts {s(all_,q<0):+.1%} | "+", ".join(f"{g} {s(all_,x):+.1%} (funding {s(fund,x):+.1%})" for g,x in groups.items()),flush=True)
        assert abs(all_.sum()-h.sum())<.02*abs(h.sum()),(all_.sum(),h.sum())
    print(round(time.time()-t0),"s")
