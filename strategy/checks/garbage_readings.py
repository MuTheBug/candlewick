# 0.30.0's readings at minute 57: everything after a chosen moment is replaced by garbage (minute prices and turnover after that minute, funding after the coming full hour, premium, open interest and accounts); the 211 readings of all hours up to it must stay the same. The moment: 57 minutes past the hour that row `cut` stands for
import sys; ARG=sys.argv[1:]; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, tails as TL, relearn as RL, appengine3 as A3, second_fit as SF, rounds.w4 as W4, rounds.k1 as K1
t0=time.time(); day,hour=ARG[0],int(ARG[1]); cut=SF.row(day)+hour; end=str((pd.Timestamp(day)+pd.Timedelta(days=3)).date()); G=TL.load(end,*TL.UNIS["all"]); pr=RL.premium(G); crowd=W4.crowd_data(G); rng=np.random.default_rng(3); i=min(cut+30,len(G["c"])-2); s=None; R=[]
W0=K1.shifted(A3.window(G,pr,crowd,i),57); f=W0["first"]; c=cut-f; s=np.arange(c-47,W0["n"]); print("coins",len(W0["syms"]),"hours before the cut looked at: 48",round(time.time()-t0),"s",flush=True)
for bad in (False,True):
    W={k:(v.copy() if isinstance(v,np.ndarray) else v) for k,v in W0.items()}
    if bad:
        w=slice(c+1,None); z=lambda x,sd: np.where(np.isfinite(x),x*np.exp(rng.normal(0,sd,x.shape)),x).astype(x.dtype)
        for k in ("raw","h","l"): W[k][w]=z(W[k][w],.5)
        W["qv"][w]=z(W["qv"][w],2.); W["fund"][w]=rng.normal(0,.01,W["fund"][w].shape); W["prem"][(f+c+1)//4-f//4:]=rng.normal(0,.05,W["prem"][(f+c+1)//4-f//4:].shape)      # the four-hour premium candle that ends at the full hour is not whole at minute 57: garbage too
        for k in ("interest","accounts"): W[k][c:]=z(W[k][c:],1.)      # read an hour late: even the current hour's is not known
        W=A3.ready(W)
    X,names,hi,ci=A3.readings(W,s); K1.older(X,names,hi,ci); R.append((X,hi,ci)); print("readings",X.shape,round(time.time()-t0),"s",flush=True)
(A,ha,ca),(B,hb,cb)=R; ka,kb=(h.astype(np.int64)*10000+q for h,q in ((ha,ca),(hb,cb))); m=np.intersect1d(ka[ha<=c],kb[hb<=c]); a,b=A[np.searchsorted(ka,m)],B[np.searchsorted(kb,m)]; same=(a==b)|(np.isnan(a)&np.isnan(b)); print(f"decision for {pd.Timestamp('2020-01-01')+pd.Timedelta(hours=int(cut)+1)}: rows up to the moment {(ha<=c).sum()} | {(hb<=c).sum()}, in both {len(m)}; readings equal to the last bit: {same.mean():.6f} of {same.size}; not equal in: {[names[j] for j in np.where(~same.all(0))[0]]}")
n=np.intersect1d(ka[ha>c],kb[hb>c]); a,b=A[np.searchsorted(ka,n)],B[np.searchsorted(kb,n)]; print("after the moment they differ in",round(float(((a!=b)&~(np.isnan(a)&np.isnan(b))).mean()),3),"of the values",round(time.time()-t0),"s")
