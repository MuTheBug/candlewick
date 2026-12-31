# the last guess taken out: 0.30.0 with $200 where every coin may be traded only on the days on which Bybit's own turnover (the median day of the last 30, asked on the server that trades: checks/turnover_on_the_server.py) reached the bot's floor of $1.5M; until now that turnover was taken for 35% of Binance's, or drawn by lot (checks/thinner_on_bybit.py). Only what Bybit listed then, as Bybit charges, the funding put right
# usage: real_turnover.py FILE [Normal Max Extreme]      (needs /dev/shm/fr2_costs.npz of fund_time.py). First the arithmetic of on_the_server.py once more, whose last line must come back: what the bot may not trade there left out, nothing in its place
import sys; ARG=sys.argv[1:]; sys.argv=["x","none"]
import json, time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.k10 as K, rounds.d1 as D1, rounds.a3 as A3, rounds.z41 as Z41, checks.fund_time as F, checks.on_bybit_only as O, checks.turnover_on_the_server as R, checks.on_the_server as V; from multiprocessing import get_context
def one(l):
    ok=G["U"]&B&yes; q=p.copy(); q[~B]=np.nan; W=np.nan_to_num(A3.trade({**X,"G":{**G,"U":ok,"adv":np.maximum(adv,1.5e6)}},q,**{**Z41.FROZEN["set"],**K13.LEVEL[l],"kap":K.FROZEN["kap"]})).astype(np.float32); np.save(f"/dev/shm/l1/real_{l}.npy",W); return l,D1.small(X,W,K13.CAPS[l],200.,X["A"],X["B"],**(dict(even=.5) if l!="Normal" else {}))[0]
def left_out():
    head,books,binance=V.read("checks/orders_2026.xz"); n,june=head["days"],head["june"]; row=np.searchsorted(T.asi8,(pd.Timestamp(head["start"],unit="s")+pd.to_timedelta(np.arange(n)*24+1,unit="h")).as_unit(T.unit).asi8); may=(B&yes)[row]
    for l in head["levels"]:
        a,b=(np.sum([np.array(x)*(may[:,sy.index(c)] if k else 1) for c,x in binance[l].items()],0) for k in (0,1)); print(f"2026 to 20 December, {l}: all coins {V.month(a,0,n):+.1%} | since June {V.month(a,june,n):+.1%}; left out what the bot may not trade there {V.month(b,0,n):+.1%} | {V.month(b,june,n):+.1%}",flush=True)
if __name__=="__main__":
    t0=time.time(); h,y,m=R.unpack(open(ARG[0]).read()); at={c:i for i,c in enumerate(json.load(open("checks/bybit_days.json")))}
    X,p=K13.load(3); G=X["G"]; sy=[str(s) for s in G["syms"]]; T=pd.DatetimeIndex(G["t"]); z=np.load("/dev/shm/fr2_costs.npz"); X["P"]={"limit":(z["b"].astype(float),z["s"].astype(float))}; B,_,_=O.there(G["syms"],T); adv=np.nan_to_num(G["adv"]).astype(np.float32)
    k=np.array([at[s] for s in sy]); y,m=np.array(y)[k],np.array(m)[k]; d=np.asarray(((T-pd.Timedelta(hours=1)).normalize()-pd.Timestamp(h["from"])).days); w=(d>=0)&(d<y.shape[1]); yes=adv>=1.5e6; yes[w]=y[:,d[w]].T      # a day's answer holds from its first hour on, like the turnover of the test
    left_out(); first=np.searchsorted(T.asi8,(pd.date_range(h["from"],periods=m.shape[1],freq="MS")+pd.Timedelta(hours=1)).as_unit(T.unit).asi8)
    for a,b in (("2025-01-01","2026-01-01"),("2026-01-01","2026-12-01"),("2026-06-01","2026-12-01")):
        w=(T>=a)&(T<b); u=(G["U"]&B)[w]; f=np.array([i for i in range(len(first)) if w[first[i]]]); s,r=adv[first[f]],m[:,f].T; g=(G["U"]&B)[first[f]]&(s>=1.5e6)&(r>0); kind=np.digitize(s,(3e6,1e7,3e7)); print(f"{a}..{b}: coins to trade {(u&(adv[w]>=1.5e6)).sum(1).mean():.0f} as assumed, {(u&yes[w]).sum(1).mean():.0f} by Bybit's own turnover ({(u&yes[w]&(adv[w]>=1.5e6)).sum(1).mean():.0f} in both); of Binance's turnover Bybit has in the middle {np.median(r[g]/s[g])*.35:.2f}, a quarter of the coins under {np.quantile(r[g]/s[g],.25)*.35:.2f}; coins of $1.5M to $3M as assumed, to $10M, to $30M, over: "+", ".join(f"{np.median((r/np.maximum(s,1))[g&(kind==i)])*.35:.2f}" for i in range(4)),flush=True)
    out={}
    with get_context("fork").Pool(3) as Q:
        for l,e in Q.imap(one,ARG[1:] or ("Normal","Max","Extreme")): out[l,200.]=[e]; print(F.tell(f"{l:8s}Bybit's own turnover",e),flush=True)
    pd.to_pickle({l:np.load(f"/dev/shm/l1/real_{l}.npy") for l in ARG[1:] or ("Normal","Max","Extreme")},"/dev/shm/l1/real_W.pkl"); pd.to_pickle({"small":out},"/dev/shm/l1/real_small.pkl")      # what it held, for HOLES_W=... of live_holes.py, and what every hour made, for odds.py
    print(round(time.time()-t0),"s")
