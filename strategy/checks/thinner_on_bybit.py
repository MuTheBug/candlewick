# the test takes Bybit's turnover for 35% of Binance's in every coin. Measured (checks/bybit_turnover.py, 47 coin-days): .25 in the middle of the thin ones, and very different from coin to coin. The app reads Bybit's own turnover and leaves out what trades less than $1.5M a day there. So: 0.30.0 with $200 where every coin gets a share of its own, drawn by lot from those measured among coins of its size (three draws), on top of only what Bybit traded then
# usage: thinner_on_bybit.py [Normal Max Extreme]
import sys; ARG=sys.argv[1:]; sys.argv=["x","none"]
import json, time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.k10 as K, rounds.d1 as D1, rounds.a3 as A3, rounds.z41 as Z41, checks.fund_time as F, checks.on_bybit_only as O; from multiprocessing import get_context
def one(j):
    l,seed=j; u=np.full(len(G["syms"]),.5) if seed==0 else np.random.default_rng(seed).random(len(G["syms"])); f=np.stack([np.quantile(v,u) for v in SHARE])[kind,np.arange(len(u))]/.35; q=p.copy(); q[~B]=np.nan; g={**G,"U":G["U"]&B,"adv":adv*f}; now,then=((a>=1.5e6)&g["U"] for a in (adv,g["adv"]))
    W=np.nan_to_num(A3.trade({**X,"G":g},q,**{**Z41.FROZEN["set"],**K13.LEVEL[l],"kap":K.FROZEN["kap"]})).astype(np.float32); return j,int(now[w].sum(1).mean()),int(then[w].sum(1).mean()),D1.small(X,W,K13.CAPS[l],200.,X["A"],X["B"],**(dict(even=.5) if l!="Normal" else {}))[0]
if __name__=="__main__":
    t0=time.time(); R=json.load(open("checks/bybit_turnover.json")); m=[(v[0],v[2]/v[3]) for v in R.values() if v[1]==200]; SHARE=[np.array([q for lo,q in m if (lo<3e6,lo==3e6,lo>3e6)[i]]) for i in range(3)]; print("shares measured:",[(len(v),round(float(np.median(v)),2)) for v in SHARE])
    X,p=K13.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); z=np.load("/dev/shm/fr2_costs.npz"); X["P"]={"limit":(z["b"].astype(float),z["s"].astype(float))}; B,_,_=O.there(G["syms"],T); w=(T>="2026-01-01")&(T<"2026-12-01"); adv=np.nan_to_num(G["adv"]).astype(np.float32); kind=np.digitize(adv,(3e6,1e7))
    with get_context("fork").Pool(3) as Q:
        for (l,s),a,b,h in Q.imap(one,[(l,s) for l in ARG or ("Normal","Max","Extreme") for s in (0,1,2,3)]): print(F.tell(f"{l:8s}{'every coin the middle share' if s==0 else f'shares drawn, {s}'}",h),f"| coins to trade in 2026: {b} instead of {a}",flush=True)
    print(round(time.time()-t0),"s")
