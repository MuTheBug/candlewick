# the forecasts of checks/coming_funding_effect.py, traded: the same months with the coming funding rate as it finally was, moved by its last three minutes, and not known. $200, costs as Bybit charges, funding put right
import sys; sys.argv=["x","none"]
import glob, time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.k10 as K, rounds.d1 as D1, rounds.a3 as A3, rounds.z41 as Z41; from multiprocessing import get_context
def one(j):
    l,n=j; q=p.copy(); days=[]
    for f in sorted(glob.glob("/dev/shm/fr2_cf_*.npz")):
        z=np.load(f,allow_pickle=True); at={s:i for i,s in enumerate(G["syms"])}; c=np.array([at.get(s,-1) for s in z["syms"]]); r=int(z["first"])-X["lo"]-1+np.arange(len(z[n])); q[np.ix_(r,c[c>=0])]=z[n][:,c>=0]; days.append((T[r[0]],T[r[-1]]))
    W=np.nan_to_num(A3.trade(X,q,**{**Z41.FROZEN["set"],**K13.LEVEL[l],"kap":K.FROZEN["kap"]})).astype(np.float32); h=pd.Series(D1.small(X,W,K13.CAPS[l],200.,X["A"],X["B"],**(dict(even=.5) if l!="Normal" else {}))[0]).astype(float); return j,[(a,b,float((1+h[a:b]).prod()-1)) for a,b in days]
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); z=np.load("/dev/shm/fr2_costs.npz"); X["P"]={"limit":(z["b"].astype(float),z["s"].astype(float))}
    with get_context("fork").Pool(3) as Q:
        for (l,n),v in Q.imap(one,[(l,n) for l in ("Normal","Max") for n in ("asit","moved","unknown")]): print(l,dict(asit="rate as finally paid",moved="as it stands three minutes before",unknown="not known")[n],", ".join(f"{a:%d %b}-{b:%d %b %Y} {x:+.1%}" for a,b,x in v),flush=True)
    print(round(time.time()-t0),"s")
