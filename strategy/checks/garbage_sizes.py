# do the position sizes see the future? Everything the optimiser reads (forecasts, prices, funding, volatility, turnover, costs, correlations, daily book) is replaced by garbage from 1 April 2025 on: the positions up to then must stay the same to the last bit
import sys; sys.argv=["x","none"]
import time, copy, numpy as np, pandas as pd, rounds.b1 as B1, rounds.a3 as A3, rounds.k10 as K, rounds.z41 as Z41
t0=time.time(); X,p=B1.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); a=int(np.searchsorted(T,pd.Timestamp("2025-04-01"))); e=int(np.searchsorted(T,pd.Timestamp("2025-05-01"))); e=e//24*24; rng=np.random.default_rng(1); kw={**Z41.FROZEN["set"],**K.LEVEL["Max"]}; C,m0=X["M"]; nd=(e-m0)//24+1
def part(X,p,bad):      # the stretch up to 1 May; with `bad`, garbage after 1 April
    g={k:(v[:e].copy() if isinstance(v,np.ndarray) and v.ndim>=1 and len(v)==G["n"] else v) for k,v in G.items()}; g["n"]=e; q=p[:e].copy(); b=X["bk"][:e].copy(); c=C[:nd].copy()
    if bad:
        w=slice(a+1,e)
        for k in ("vol","adv","cost","pf","beta"): 
            if k in g and isinstance(g[k],np.ndarray): g[k][w]=np.where(np.isfinite(g[k][w]),g[k][w]*np.exp(rng.normal(0,1,g[k][w].shape)),g[k][w])
        g["r"][w]=rng.normal(0,.05,g["r"][w].shape); g["pay"][w]=rng.normal(0,.01,g["pay"][w].shape); g["U"][w]=rng.random(g["U"][w].shape)<.3; q[w]=np.where(np.isfinite(q[w]),rng.normal(0,.1,q[w].shape),np.nan); b[w]=rng.normal(0,.05,b[w].shape); d=(a-m0)//24+1
        for i in range(d,nd): c[i]=np.eye(c.shape[1],dtype=c.dtype)
    return dict(G=g,bk=b,M=(c,m0),A=X["A"],B=X["B"],P=X["P"]),q
W=[A3.trade(*part(X,p,bad),**kw) for bad in (False,True)]
print("hours compared:",a+1-m0,"positions identical up to the cut:",bool(np.array_equal(np.nan_to_num(W[0][:a+1]),np.nan_to_num(W[1][:a+1]))),"| after it they differ:",bool((np.nan_to_num(W[0][a+1:])!=np.nan_to_num(W[1][a+1:])).any()),"| largest position before:",round(float(np.abs(np.nan_to_num(W[0][:a+1])).max()),3),round(time.time()-t0),"s")
