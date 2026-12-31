# the funding rate of the coming full hour as it stands at minute 57 against the one that is paid three minutes later (the test took the paid one): Binance's premium index minute by minute, for coin-days drawn by lot in 2025-06..2026-11, half of them among the days with the wildest funding
# rate = mean premium of the interval (later minutes weigh more: 1, 2, 3, ..) + clamp(interest - it, +-.05%), so three minutes of 480, 240 or 60 are missing
import io, sys, time, zipfile, urllib.request, numpy as np, pandas as pd; from concurrent.futures import ThreadPoolExecutor
def day(a):
    s,d=a
    for n in range(3):
        try: b=urllib.request.urlopen(f"https://data.binance.vision/data/futures/um/daily/premiumIndexKlines/{s}/1m/{s}-1m-{d}.zip",timeout=20).read(); break
        except Exception as e:
            if "404" in str(e) or n==2: return a,None
            time.sleep(1+n)
    f=zipfile.ZipFile(io.BytesIO(b)); x=pd.read_csv(io.BytesIO(f.read(f.namelist()[0])),header=None,low_memory=False); x=x[pd.to_numeric(x[0],errors="coerce").notna()].astype(float); m=np.full(1440,np.nan); k=((x[0].values//60000)%1440).astype(int); m[k]=x[4].values; return a,m
def rate(p,n): w=np.arange(1,len(p)+1.); ok=np.isfinite(p); P=(w*p)[ok].sum()/w[ok].sum(); i=1e-4*n/8; return P+np.clip(i-P,-5e-4,5e-4)
if __name__=="__main__":
    t0=time.time(); z=np.load("/dev/shm/fr2_G.npz"); T=pd.DatetimeIndex(z["t"]); S=z["syms"]; f=z["fund"]; U=z["U"]; a,b=np.searchsorted(T,[pd.Timestamp("2025-06-01"),pd.Timestamp("2026-12-01")]); d0=T[a:b].normalize(); D=pd.DatetimeIndex(sorted(set(d0))); H=np.abs(f[a:b])*U[a:b]; n=len(D); day_=np.searchsorted(D,d0); wild=np.zeros((n,len(S))); np.maximum.at(wild,day_,H); some=np.zeros((n,len(S)),bool); np.logical_or.at(some,day_,U[a:b]); r=np.random.default_rng(4); i,j=np.nonzero(some); q=r.choice(len(i),150,replace=False); top=np.argsort(-np.where(wild>.0008,r.random(wild.shape),0),axis=None)[:150]; J=[(str(S[y]),str(D[x].date())) for x,y in zip(i[q],j[q])]+[(str(S[y]),str(D[x].date())) for x,y in zip(*np.unravel_index(top,wild.shape))]; J=list(dict.fromkeys(J))
    with ThreadPoolExecutor(6) as P: R=dict(P.map(day,J))
    o=[]; ix={str(s):k for k,s in enumerate(S)}
    for (s,d),m in R.items():
        if m is None or np.isfinite(m).mean()<.95: continue
        t=pd.Timestamp(d); k=int(np.searchsorted(T,t)); rows=np.arange(k,min(k+24,len(T))); h=[int((T[q]-t).total_seconds()//3600) for q in rows if f[q,ix[s]]!=0 and T[q]>t]; g=np.diff([0]+h)
        for e,n in zip(h,g):
            if n in (1,2,4,8): p=m[(e-n)*60:e*60]; o.append((s,d,e,n,f[int(np.searchsorted(T,t+pd.Timedelta(hours=e))),ix[s]],rate(p,n),rate(p[:-3],n)))
    O=pd.DataFrame(o,columns="s d h every paid whole early".split()); print(len(R),"coin-days,",len(O),"fundings; the formula gives the paid rate:",round(float(np.corrcoef(O.paid,O.whole)[0,1]),4),"alike, usual gap",f"{(O.paid-O.whole).abs().median()*1e4:.2f} bps")
    for n,x in [("all",O)]+[(f"every {k} hours",O[O.every==k]) for k in (1,4,8)]+[("paid .1% and more",O[O.paid.abs()>=1e-3])]:
        if len(x)>5: e=(x.early-x.whole).abs()*1e4; print(f"{n:20s} {len(x):5d} | rate as it stands three minutes before against the final one: alike {np.corrcoef(x.early,x.whole)[0,1]:.5f}, usual gap {e.median():.3f} bps, nine in ten under {e.quantile(.9):.2f}, most {e.max():.1f}; usual rate {x.whole.abs().median()*1e4:.2f} bps; same sign {(np.sign(x.early)==np.sign(x.whole)).mean():.1%}")
    O.to_pickle("/dev/shm/fr2_early.pkl"); print(round(time.time()-t0),"s")
