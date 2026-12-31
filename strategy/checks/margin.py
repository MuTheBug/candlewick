# does Bybit's margin hold what the bot wants? The app asks for 10x leverage at Normal and 20x above it, or what the coin allows if that is less; a position ties up its value / leverage. Hour by hour for $200, with guesses of what small coins allow (their real limits: checks/on_the_server.py)
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.d1 as D1, checks.fund_time as F; from multiprocessing import get_context
def one(l): seen=[]; h,n,g=D1.small(X,W[l],K13.CAPS[l],200.,"2025-01-01","2026-12-01",look=seen,**(dict(even=.5) if l!="Normal" else {})); return l,np.stack(seen)/200.
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; W=pd.read_pickle("/dev/shm/fr2_W.pkl"); z=np.load("/dev/shm/fr2_costs.npz"); X["P"]={"limit":(z["b"].astype(float),z["s"].astype(float))}; Z=F.zone(G["syms"]); T=np.where((G["t"]>=pd.Timestamp("2025-01-01"))&(G["t"]<pd.Timestamp("2026-12-01")))[0]; adv=np.nan_to_num(G["adv"][T]); small3,small10=adv<3e6,adv<1e7
    with get_context("fork").Pool(3) as Q: H=dict(Q.map(one,["Normal","Max","Extreme"]))
    for l,q in H.items():
        a=np.abs(q); L=10 if l=="Normal" else 20; print(f"{l}: holds {a.sum(1).mean():.1f}x on average, at most {a.sum(1).max():.1f}x; zone's coins {(a*Z).sum()/a.sum():.0%} of it, others under $3M a day {(a*small3*~Z).sum()/a.sum():.0%}, $3M to $10M {(a*(small10&~small3)*~Z).sum()/a.sum():.0%}")
        for n,cz,c3,c10 in (("zone and small coins 25x",25,25,25),("zone 12x, others 25x",12,25,25),("zone 10x, under $3M 12x",10,12,25),("zone 5x, others 25x",5,25,25),("zone 5x, under $3M 10x, under $10M 12x",5,10,12),("all under $10M 5x",5,5,5)):
            lev=np.where(Z[None],cz,np.where(small3,c3,np.where(small10,c10,50))); m=(a/np.minimum(L,lev)).sum(1); print(f"   {n:42s} margin tied up: middle {np.median(m):.0%}, one hour in a hundred over {np.quantile(m,.99):.0%}, most {m.max():.0%}; hours over 90%: {(m>.9).mean():.1%}, over 100%: {(m>1).mean():.1%}")
    print(round(time.time()-t0),"s")
