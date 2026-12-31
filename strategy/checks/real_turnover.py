# the last guess taken out: 0.30.0 with $200 where every coin may be traded only while Bybit's own turnover (the median day of the last 30, checks/turnover_on_the_server.py, asked on the server that trades) is over the bot's floor of $1.5M; until now that turnover was taken for 35% of Binance's, or drawn by lot (checks/thinner_on_bybit.py). Only what Bybit listed then, as Bybit charges, the funding put right
# usage: real_turnover.py FILE [Normal Max Extreme]      (needs /dev/shm/fr2_costs.npz of fund_time.py)
import sys; ARG=sys.argv[1:]; sys.argv=["x","none"]
import json, time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.k10 as K, rounds.d1 as D1, rounds.a3 as A3, rounds.z41 as Z41, checks.fund_time as F, checks.on_bybit_only as O, checks.turnover_on_the_server as R; from multiprocessing import get_context
def one(j):
    l,g,q=j[0],{**G,"U":G["U0"]&B,"adv":(adv,real)[j[1]=="Bybit's own turnover"]},p.copy(); q[~B]=np.nan; W=np.nan_to_num(A3.trade({**X,"G":g},q,**{**Z41.FROZEN["set"],**K13.LEVEL[l],"kap":K.FROZEN["kap"]})).astype(np.float32); return j,D1.small(X,W,K13.CAPS[l],200.,X["A"],X["B"],**(dict(even=.5) if l!="Normal" else {}))[0]
if __name__=="__main__":
    t0=time.time(); h,x=R.unpack(open(ARG[0]).read()); names=list(json.load(open("checks/bybit_days.json"))); at={c:i for i,c in enumerate(names)}; x=np.array(x)
    X,p=K13.load(3); G=X["G"]; G["U0"]=G["U"]; T=pd.DatetimeIndex(G["t"]); z=np.load("/dev/shm/fr2_costs.npz"); X["P"]={"limit":(z["b"].astype(float),z["s"].astype(float))}; B,_,_=O.there(G["syms"],T); adv=np.nan_to_num(G["adv"]).astype(np.float32); k=((T.normalize()-pd.Timestamp(h["from"])).days//int(h["every"])).values; real=adv.copy(); w=k>=0; real[w]=x[[at[str(s)] for s in G["syms"]]][:,np.minimum(k[w],x.shape[1]-1)].T      # what is known at the last of the ten-day steps
    for a,b in (("2025-01-01","2026-01-01"),("2026-01-01","2026-12-01"),("2026-06-01","2026-12-01")):
        w=(T>=a)&(T<b); u=(G["U"]&B)[w]; s,r=adv[w],real[w]; kind=np.digitize(s,(3e6,1e7,3e7)); m=u&(s>=1.5e6)&(r>0); print(f"{a}..{b}: coins to trade {(u&(s>=1.5e6)).sum(1).mean():.0f} as assumed, {(u&(r>=1.5e6)).sum(1).mean():.0f} by Bybit's own turnover; Bybit's share of Binance's in the middle {np.median(r[m]/s[m])*.35:.2f}; by size (under $3M, to $10M, to $30M, over): "+", ".join(f"{np.median((r/np.maximum(s,1))[m&(kind==i)])*.35:.2f}" for i in range(4)),flush=True)
    with get_context("fork").Pool(3) as Q:
        for (l,n),e in Q.imap(one,[(l,n) for n in ("Bybit's own turnover","35% of Binance's") for l in ARG[1:] or ("Normal","Max","Extreme")]): print(F.tell(f"{l:8s}{n}",e),flush=True)
    print(round(time.time()-t0),"s")
