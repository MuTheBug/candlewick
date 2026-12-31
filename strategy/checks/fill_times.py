# which orders of 0.30.0 (sent at minute 58) are filled before the full hour, and which after it? For each coin and hour of 2025-26, buying and selling; the same rule and minutes as in the test (rounds/a6.py, k2.py costs 57:1)
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, limits as L, rounds.a1 as A; from multiprocessing import get_context
t0=time.time(); z=np.load("/dev/shm/fr2_G.npz"); T=pd.DatetimeIndex(z["t"]); S=[str(s) for s in z["syms"]]; a0,b0=int(np.searchsorted(T,pd.Timestamp("2024-12-01"))),len(T)
def one(j):
    s,i,m=j; q=A.minutes(s,m)
    if q is None: return None
    x,tick=q; c=pd.Series(x[:,2]).ffill(limit=120).values.astype(float); H=len(x)//60; t=int((pd.Timestamp(m+"-01")-T[0]).total_seconds()//3600)+np.arange(H); w=(t>=a0)&(t<b0); t,h=t[w],np.arange(H)[w]*60
    if not len(t): return None
    pad=np.vstack([x,np.full((60,3),np.nan,x.dtype)]); p0=c[h+57]; ok=np.isfinite(p0); W=np.stack([pad[b:b+16] for b in h[ok]+57]).astype(np.float32) if ok.any() else None
    if W is None: return None
    o=np.zeros((2,len(t)),np.int8); dead=np.zeros(len(t),bool); nan=np.isnan(W[:,1:,2]).all(1); still=(np.nanmax(np.where(np.isfinite(W[:,1:,0]),W[:,1:,0],-1),1)<=np.nanmin(np.where(np.isfinite(W[:,1:,1]),W[:,1:,1],1e30),1)*(1+1e-9)); dead[ok]=nan|still
    for u,sd in enumerate((1.,-1.)): f,lim,mi=L.fill(W,p0[ok],np.full(ok.sum(),tick),np.full(ok.sum(),sd),0.,1,15,0.,1); o[u,ok]=np.where(lim,mi,99)
    gap=np.zeros(len(t),bool); gap[ok]=nan
    return i,t,o,dead,gap
if __name__=="__main__":
    N=len(S); M=np.zeros((2,b0,N),np.int8); D=np.zeros((b0,N),bool); E=np.zeros((b0,N),bool)
    with get_context("fork").Pool(2) as Q:
        for r in Q.imap_unordered(one,[(s,i,str(m)) for m in pd.period_range("2024-12","2026-12",freq="M") for i,s in enumerate(S)],chunksize=20):
            if r is not None: i,t,o,d,g=r; M[:,t,i]=o; D[t,i]=d; E[t,i]=g
    np.savez("/dev/shm/fr2_late.npz",M=M,dead=D,gap=E); u=z["U"]; k=M[0]>0; print("hours with minutes",k.sum(),"| limit buys filled in minute 58, 59, after the full hour, at market after 15 minutes:",[round(float(x),3) for x in ((M[0][k&u]==1).mean(),(M[0][k&u]==2).mean(),((M[0][k&u]>2)&(M[0][k&u]<99)).mean(),(M[0][k&u]==99).mean())],"| no price move at all in the 15 minutes:",round(float(D[k&u].mean()),5),"no minutes at all:",round(float(E[k&u].mean()),6),round(time.time()-t0),"s")
