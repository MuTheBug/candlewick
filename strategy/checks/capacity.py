# how much money the strategy can carry: what an order takes of the coin's turnover in the 15 minutes it has, for accounts of different size (0.30.0's own books)
import sys; sys.argv=["x","none"]
import numpy as np, pandas as pd, rounds.b1 as B1
W,_=pd.read_pickle("/dev/shm/fr_30.pkl"); X,p=B1.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); k=np.where((T>=pd.Timestamp("2026-01-01"))&(T<pd.Timestamp("2026-12-01")))[0]; adv=np.nan_to_num(np.asarray(G["adv"],float))[k]
for l in ("Normal","Max","Extreme"):
    w=W[l][k]; held=np.zeros(w.shape[1]); d=np.zeros_like(w)
    for i in range(len(w)): x=w[i]-held; go=(np.abs(x)>.2*np.abs(w[i]))|(w[i]==0); d[i]=np.where(go,x,0); held=held+d[i]
    a=np.abs(d); share=a/np.maximum(adv/96,1e3); o=[]
    for m in (200,2000,20000,100000,1000000): s=share*m; o.append(f"${m:,}: {np.average(s[a>0],weights=a[a>0]):.2%} on average, over 5% for {a[s>.05].sum()/a.sum():.0%} of the money traded")
    print(l,"| "+" | ".join(o),flush=True)
