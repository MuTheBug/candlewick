# his second test, as far as it can be made here: 0.30.0 with $200 when it may trade only what Bybit really traded then. From Bybit's public archive (one file a day for each contract): a coin counts from 14 days after its first day there until its last one; what Bybit never had is left out. Forecasts as before
import sys; ARG=sys.argv[1:]; sys.argv=["x","none"]
import json, time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.k10 as K, rounds.d1 as D1, rounds.a3 as A3, rounds.z41 as Z41, checks.fund_time as F; from multiprocessing import get_context
def there(syms,T,wait=14):      # was the coin on Bybit in each hour? None: its page was refused (counted as there)
    J=json.load(open("checks/bybit_days.json")); o=np.zeros((len(T),len(syms)),bool); d=T.normalize(); no,un=[],[]
    for i,s in enumerate(syms):
        v=J.get(str(s),"?")
        if v=="?" or v=="refused": o[:,i]=True; un.append(str(s))
        elif not v: no.append(str(s))
        else:
            for a,b in v["spans"]: o[:,i]|=(d>=pd.Timestamp(a)+pd.Timedelta(days=wait))&(d<=pd.Timestamp(b))
    return o,no,un
def one(j):
    l,n=j; kw={**Z41.FROZEN["set"],**K13.LEVEL[l],"kap":K.FROZEN["kap"]}
    if n=="as it is": W=W0[l]
    else: q=p.copy(); m=M[n]; q[~m]=np.nan; W=np.nan_to_num(A3.trade({**X,"G":{**G,"U":G["U"]&m}},q,**kw)).astype(np.float32)
    return j,D1.small(X,W,K13.CAPS[l],200.,X["A"],X["B"],**(dict(even=.5) if l!="Normal" else {}))[0]
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); W0=pd.read_pickle("/dev/shm/fr2_W.pkl"); z=np.load("/dev/shm/fr2_costs.npz"); X["P"]={**X["P"],"limit":(z["b"].astype(float),z["s"].astype(float))}; B,no,un=there(G["syms"],T); w=(T>="2025-01-01")&(T<"2026-12-01"); U=G["U"]&np.isfinite(G["pf"]); a=np.abs(W0["Max"]); print("never on Bybit:",len(no),no,"\nnot known (refused):",len(un),un[:10],f"\nof the coins it may trade {(U&~B)[w].sum()/U[w].sum():.1%} were not there at the time (2026: {(U&~B)[w&(T>='2026-01-01')].sum()/U[w&(T>='2026-01-01')].sum():.1%}); of what it held at Max {(a*~B)[w].sum()/a[w].sum():.1%} (2026: {(a*~B)[w&(T>='2026-01-01')].sum()/a[w&(T>='2026-01-01')].sum():.1%})",flush=True); M={"only what Bybit traded then":B}
    with get_context("fork").Pool(2) as Q:
        for (l,n),h in Q.imap(one,[(l,n) for l in ("Normal","Max","Extreme") for n in ("as it is",*M)]): print(F.tell(f"{l:8s}{n}",h),flush=True)
    print(round(time.time()-t0),"s")
