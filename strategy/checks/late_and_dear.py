# his first kill test, on 0.30.0: every order so many minutes late AND at the market, at the costs he asks for. A simulator of its own on raw minutes: positions of 0.30.0 (/dev/shm/fr2_W.pkl), large account, funding paid by what is really held at each full hour; a coin without a price keeps its last one until it trades again
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, rounds.a1 as A, checks.fund_time as F; from multiprocessing import get_context
LATE=(0,2,5,15,60); MARK=(57,59,2,12,57); NEXT=(0,0,1,1,1)      # orders go out at minute 58 (the price is the close of the minute that starts at 57); the minute read for each delay, and whether it lies in the next hour
z=np.load("/dev/shm/fr2_G.npz"); T=pd.DatetimeIndex(z["t"]); S=[str(s) for s in z["syms"]]; a0,b0=(int(np.searchsorted(T,pd.Timestamp(x))) for x in ("2024-12-25","2026-12-01"))
def closes(j):
    s,i,m=j; q=A.minutes(s,m)
    if q is None: return None
    c=pd.Series(q[0][:,2]).ffill(limit=120).values.astype(np.float32); H=len(c)//60; t=int((pd.Timestamp(m+"-01")-T[0]).total_seconds()//3600)+np.arange(H); w=(t>=0)&(t<len(T)); return i,t[w],np.stack([c[np.arange(H)[w]*60+u] for u in (57,59,2,12)])
def run(j):
    l,n,c=j; P=PX[(57,59,2,12).index(MARK[n])]; k0=NEXT[n]; C=COST[c]; fund=FUND; w=W[l]; N=len(S); u=np.zeros(N); last=np.zeros(N); E=1.; out=np.zeros(b0-a0); paid=traded=0.
    for k in range(a0,b0):
        p=P[k+k0].astype(float); ok=np.isfinite(p); q=np.where(ok,p,last); v=u*q; e=E+(u*(q-last)).sum()      # what the positions made since the last orders
        if n: e-=(u*q*fund[k+1]).sum()      # orders at or after the full hour: the full hour before them was paid by what was held until now
        x=w[k]*e; d=x-v; go=ok&((np.abs(d)>.2*np.maximum(np.abs(x),1e-12))|(x==0)|(np.sign(x)!=np.sign(v))); d=np.where(go,d,0.); fee=(np.abs(d)*C[k]).sum(); e-=fee; u=np.where(ok&go,(v+d)/np.where(ok,q,1.),u); last=q
        if n==0: e-=(u*q*fund[k+1]).sum()      # orders two minutes before it: the new position pays
        paid+=fee; traded+=np.abs(d).sum(); out[k-a0]=e/E-1 if k>a0 else 0.; E=max(e,1e-9)
    d=(1+pd.Series(out,T[a0:b0])).resample("D").prod()-1; d=d["2025-01-01":"2026-11-30"]; mo=lambda x: np.exp(np.log1p(x.resample("MS").apply(lambda y:(1+y).prod()-1)).mean())-1; e=(1+d).cumprod(); return j,f"{mo(d):+.1%} a month (2025 {mo(d['2025']):+.1%}, 2026 {mo(d['2026']):+.1%}, Jun-Nov 2026 {mo(d['2026-06':]):+.1%}), Sharpe {d.mean()/d.std()*365.25**.5:.2f}, fall {(e/e.cummax()-1).min():.0%}; {1e4*paid/traded:.1f} bps a trade"
if __name__=="__main__":
    t0=time.time(); PX=np.full((4,len(T)+1,len(S)),np.nan,np.float32)
    with get_context("fork").Pool(3) as Q:
        for r in Q.imap_unordered(closes,[(s,i,str(m)) for m in pd.period_range("2024-12","2026-12",freq="M") for i,s in enumerate(S)],chunksize=20):
            if r is not None: i,t,c=r; PX[:,t,i]=c
    FUND=np.nan_to_num(z["fund"]).astype(float); print("prices",round(time.time()-t0),"s",flush=True); W={l:np.nan_to_num(x).astype(float) for l,x in pd.read_pickle("/dev/shm/fr2_W.pkl").items() if l!="Extreme"}; Z=F.zone(S); adv=np.nan_to_num(z["adv"]); slip=np.nan_to_num(z["cost"]-5.5e-4,nan=20e-4)
    his=lambda x: np.where(Z,x,np.where(adv<1e7,10e-4,6.5e-4)); COST={"taker, slippage by turnover, zone's fees":slip+np.where(Z,11e-4,5.5e-4),"zone 15, under $10M 10, others 6.5 bps":his(15e-4),"zone 25, under $10M 10, others 6.5 bps":his(25e-4)}
    with get_context("fork").Pool(3) as Q:
        for (l,n,c),s in Q.imap(run,[(l,n,c) for l in W for c in COST for n in range(5)]): print(f"{l:7s}{LATE[n]:3d} min late, {c:42s}{s}",flush=True)
    print(round(time.time()-t0),"s")
