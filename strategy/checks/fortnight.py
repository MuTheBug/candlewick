# what can two weeks of live trading show? His marks for "alive" and "dead", held against every fortnight of the backtest itself: how often does the tested bot, whose edge is real there, look dead, and how often would forecasts without any worth (those of another time) look alive?
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.d1 as D1, checks.fund_time as F; from multiprocessing import get_context
def one(l): return l,pd.Series(D1.small(X,W[l],K13.CAPS[l],200.,X["A"],X["B"],**(dict(even=.5) if l!="Normal" else {}))[0]).astype(float)
def ranks(x): o=np.argsort(np.argsort(x)).astype(float); return o-o.mean()
def likeness(k):      # each hour's rank correlation of forecast and the next 12 hours' move, coins the bot may trade
    o=np.full(len(k),np.nan); f=np.full(len(k),np.nan)
    for i,t in enumerate(k):
        y=pf[t+12]/pf[t]-1; m=np.isfinite(y)&np.isfinite(p[t])&U[t]
        if m.sum()>50: a,b=ranks(p[t][m]),ranks(y[m]); o[i]=(a*b).sum()/np.sqrt((a*a).sum()*(b*b).sum())
        s=t-24*45-6
        if s>0:
            m=np.isfinite(y)&np.isfinite(p[s])&U[t]
            if m.sum()>50: a,b=ranks(p[s][m]),ranks(y[m]); f[i]=(a*b).sum()/np.sqrt((a*a).sum()*(b*b).sum())
    return o,f
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); W=pd.read_pickle("/dev/shm/fr2_W.pkl"); z=np.load("/dev/shm/fr2_costs.npz"); X["P"]={"limit":(z["b"].astype(float),z["s"].astype(float))}; pf=G["pf"].astype(float); U=G["U"]; k=np.where((T>="2025-01-01")&(T<"2026-12-08"))[0]
    with get_context("fork").Pool(3) as Q: L_=Q.map_async(likeness,np.array_split(k,24)); H=dict(Q.imap(one,("Normal","Max"))); r=L_.get()
    c=pd.Series(np.concatenate([x[0] for x in r]),T[k]); w=pd.Series(np.concatenate([x[1] for x in r]),T[k]); d=c.resample("D").mean(); e=w.resample("D").mean(); print(f"rank correlation with the next 12 hours: 2025 {c['2025'].mean():+.4f}, 2026 {c['2026'].mean():+.4f}, Jun-Nov 2026 {c['2026-06':'2026-11'].mean():+.4f}; with forecasts 45 days old {w.mean():+.4f}")
    a,b=d.rolling(14).mean().dropna(),e.rolling(14).mean().dropna()
    for n,q in (("2025-26",slice("2025-01","2026-11")),("2026",slice("2026-01","2026-11")),("Jun-Nov 2026",slice("2026-06","2026-11"))): x,y=a[q],b[q]; print(f"{n}: fortnights of the tested bot: {(x>=.02).mean():.0%} at his mark for alive (.020 and more), {(x<=.005).mean():.0%} at his mark for dead (.005 and less), from {x.min():+.3f} to {x.max():+.3f}; worthless forecasts: {(y>=.02).mean():.0%} alive, {(y<=.005).mean():.0%} dead, spread +-{y.std():.3f}")
    for l,h in H.items():
        x=(1+h).resample("D").prod()-1
        for n,q in (("2025-26",slice("2025-01","2026-11")),("Jun-Nov 2026",slice("2026-06","2026-11"))): v=np.expm1(np.log1p(x[q]).rolling(14).sum().dropna()); print(f"{l} {n}: a fortnight's result: middle {v.median():+.0%}, one in twenty under {v.quantile(.05):+.0%}, one in twenty over {v.quantile(.95):+.0%}; lost money in {(v<0).mean():.0%}")
    print(round(time.time()-t0),"s")
