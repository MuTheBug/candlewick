# "since June only thin, new coins earn": has the forecast itself got worse there, or do prices only move less? Rank correlation of the forecast with the next 12 hours among coins of like size, the spread of those moves, and what one trade earns by it
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, rounds.k13 as K13, checks.fund_time as F; from multiprocessing import get_context
def ranks(x): o=np.argsort(np.argsort(x)).astype(float); return o-o.mean()
CLASS=("Innovation Zone","under $3M a day","$3M to $10M","$10M to $30M","over $30M")
def hours(k):      # -> [hour, class]: rank correlation, spread of the 12-hour moves, how far the best fifth beats the worst fifth
    o=np.full((len(k),len(CLASS),3),np.nan)
    for i,t in enumerate(k):
        y=pf[t+12]/pf[t]-1; ok=np.isfinite(y)&np.isfinite(p[t])&U[t]
        for j in range(len(CLASS)):
            m=ok&(kind[t]==j)
            if m.sum()<10: continue
            a,b=ranks(p[t][m]),ranks(y[m]); q=max(1,m.sum()//5); s=np.argsort(p[t][m]); v=np.clip(y[m],-.5,.5); o[i,j]=(a*b).sum()/np.sqrt((a*a).sum()*(b*b).sum()),v.std(),v[s[-q:]].mean()-v[s[:q]].mean()
    return o
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); pf=G["pf"].astype(float); U=G["U"]; adv=np.load("/dev/shm/fr2_G.npz")["adv"][:len(T)]; Z=F.zone(G["syms"]); kind=np.where(Z,0,np.digitize(np.nan_to_num(adv),(3e6,1e7,3e7))+1); k=np.where((T>="2025-01-01")&(T<"2026-12-08"))[0][::2]
    with get_context("fork").Pool(3) as Q: R=np.concatenate(Q.map(hours,np.array_split(k,24)))
    print(f"{'coins at a time':18s}"+", ".join(f"{n} {((kind[k]==j)&U[k]).sum(1).mean():.0f}" for j,n in enumerate(CLASS))); print(f"{'':18s}"+"".join(f"{n:>39s}" for n in ("2025 Jan-Jun","2025 Jul-Dec","2026 Jan-May","2026 Jun-Nov")))
    for j,n in enumerate(CLASS):
        s=f"{n:18s}"
        for a,b in (("2025-01","2025-07"),("2025-07","2026-01"),("2026-01","2026-06"),("2026-06","2026-12")):
            w=(T[k]>=a)&(T[k]<b); x=R[w,j]; g=np.isfinite(x[:,0]); q=pd.Series(x[:,0],T[k][w]).resample("5D").mean().dropna(); s+=f"{'':4s}"+(f"{np.nanmean(x[:,0]):+.3f} +-{q.std()/len(q)**.5:.3f}, moves {np.nanmean(x[:,1]):.1%}, {1e4*np.nanmean(x[:,2]):+4.0f} bps" if g.mean()>.3 else "too few")
        print(s)
    print(round(time.time()-t0),"s")
