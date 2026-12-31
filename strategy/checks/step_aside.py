# an order that waits in the book at the full hour is run over by the funding: the price falls (or rises) by the rate in the first minute after it, whoever is filled then has bought before the fall and got no funding. What if such orders are taken out for that minute? For each coin and hour of 2025-26: cost and time of the fill, as the app does it and with the order out of the book from the full hour until a minute after it
# -> /dev/shm/fr2_aside.npz: cost[way, side, row, coin] (against the price at minute 59 as in the test, fees and slippage in it, usual fees), late[way, side, row, coin] (filled after the full hour); way 0 as it is, 1 stepping aside
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, numba as nb, limits as L, rounds.a1 as A; from multiprocessing import get_context
@nb.njit(cache=True)
def fill(X,p0,tick,side,last,first,skip):      # limits.fill with off 0, every 1, through 0; in minute `skip` (counted as in X) the order is not in the book
    n=len(p0); cost=np.zeros(n); lim=np.zeros(n,np.bool_); mins=np.zeros(n,np.int64)
    for k in range(n):
        s=side; p=p0[k]; tk=tick; P=p-s*tk; P=np.floor(P/tk+1e-6)*tk if s>0 else np.ceil(P/tk-1e-6)*tk; done=False
        for m in range(first,first+last):
            j=1 if s>0 else 0; x=X[k,m,j]
            if m!=skip and x==x and (P-x)*s>=tk*.999: cost[k]=s*(P/p0[k]-1); lim[k]=True; mins[k]=m-first+1; done=True; break
            c=X[k,m,2]
            if c==c: p=c
            P=p-s*tk; P=np.floor(P/tk+1e-6)*tk if s>0 else np.ceil(P/tk-1e-6)*tk
        if not done: cost[k]=s*(p/p0[k]-1); mins[k]=99
    return cost,lim,mins
t0=time.time(); z=np.load("/dev/shm/fr2_G.npz"); T=pd.DatetimeIndex(z["t"]); S=[str(s) for s in z["syms"]]; a0,b0=int(np.searchsorted(T,pd.Timestamp("2024-12-01"))),len(T); slip=(z["cost"]-5.5e-4).astype(np.float32)
def one(j):
    s,i,m=j; q=A.minutes(s,m)
    if q is None: return None
    x,tick=q; c=pd.Series(x[:,2]).ffill(limit=120).values.astype(float); cc=np.r_[c,np.full(60,np.nan)]; H=len(x)//60; t=int((pd.Timestamp(m+"-01")-T[0]).total_seconds()//3600)+np.arange(H); w=(t>=a0)&(t<b0); t,h=t[w],np.arange(H)[w]*60
    if not len(t): return None
    pad=np.vstack([x,np.full((60,3),np.nan,x.dtype)]); p0,ref=cc[h+57],cc[h+58]; ok=np.isfinite(p0)&np.isfinite(ref)
    if not ok.any(): return None
    W=np.stack([pad[b:b+16] for b in h[ok]+57]).astype(np.float32); C=np.full((2,2,len(t)),np.nan,np.float32); E=np.zeros((2,2,len(t)),bool)
    for way,skip in enumerate((-1,3)):
        for u,sd in enumerate((1.,-1.)): f,lim,mi=fill(W,p0[ok],tick,sd,15,1,skip); C[way,u,ok]=f+sd*(p0[ok]/ref[ok]-1)+np.where(lim,2e-4,5.5e-4+slip[t[ok],i]); E[way,u,ok]=mi>2
    return i,t,C,E
if __name__=="__main__":
    N=len(S); C=np.full((2,2,b0,N),np.nan,np.float32); E=np.zeros((2,2,b0,N),bool)
    with get_context("fork").Pool(2) as Q:
        for r in Q.imap_unordered(one,[(s,i,str(m)) for m in pd.period_range("2024-12","2026-12",freq="M") for i,s in enumerate(S)],chunksize=20):
            if r is not None: i,t,c,e=r; C[:,:,t,i]=c; E[:,:,t,i]=e
    np.savez("/dev/shm/fr2_aside.npz",cost=C,late=E); M=np.load("/dev/shm/fr2_late.npz")["M"]; k=np.isfinite(C[0,0]); print("same fill times as before:",[(E[0,u][k]==(M[u][k]>2)).mean() for u in (0,1)])
    pay=np.vstack([z["fund"][1:],z["fund"][-1:]]).astype(float); u=z["U"]&k
    for a,b in ((-1,-50e-4),(-50e-4,-20e-4),(-20e-4,-5e-4),(-5e-4,5e-4),(5e-4,1)):
        w=u&(pay>=a)&(pay<b); true=lambda way,sd: C[way,sd][w]+(-1 if sd==0 else 1)*np.where(E[way,sd][w],pay[w],0)-0.
        print(f"funding {a*1e4:g} to {b*1e4:g} bps ({w.sum()} coin-hours, on average {pay[w].mean()*1e4:+.1f}): what an order costs, the funding it missed or was spared counted, bps: buy {np.nanmean(true(0,0))*1e4:.1f}, stepping aside {np.nanmean(true(1,0))*1e4:.1f}; sell {np.nanmean(true(0,1))*1e4:.1f}, stepping aside {np.nanmean(true(1,1))*1e4:.1f}; as the test had it: buy {np.nanmean(C[0,0][w])*1e4:.1f}, sell {np.nanmean(C[0,1][w])*1e4:.1f}")
    print(round(time.time()-t0),"s")
