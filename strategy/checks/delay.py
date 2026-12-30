# a simulator written anew, on raw minutes: the book of the backtest (0.29.0, Max or Normal), traded at the market so many minutes AFTER the hour whose data it was decided on. Own prices (fr/prices.py), own funding (raw files), taker's fee, half a spread of slippage; nothing of the backtest's code but the wished book itself.
import sys, time, numpy as np, pandas as pd; from multiprocessing import get_context
R="data/new/"; A0=pd.Timestamp("2024-12-01")
P=np.load("/dev/shm/fr_prices.npy",mmap_mode="r"); syms=[str(s) for s in np.load("/dev/shm/fr_syms.npy")]; DEL=[0,2,5,15,30]; H=pd.read_pickle("/dev/shm/fr_books29.pkl"); z=np.load("/dev/shm/fr_zone.npz"); Zone=z["Z"]
G0=pd.Timestamp("2024-08-04 01:00:00")      # the full hour at which row 0 of the books was decided
def funding():      # rate paid at each full hour (raw files, their own time stamps)
    F=np.zeros((P.shape[1],len(syms)),np.float32)
    for i,s in enumerate(syms):
        d=pd.read_parquet(f"{R}fund/{s}.parquet"); k=((d.t.values//1000-A0.timestamp())//3600).astype(int); w=(k>=0)&(k<len(F)); F[k[w],i]=d.rate.values[w]
    return F
def run(j):      # book, delay in minutes, cost in bps at each trade (None: taker 5.5 + slippage by turnover), sign (+1; -1: the book upside down)
    name,late,cost,sg=j; W=H[name]; a=int((A0-G0).total_seconds()//3600); W=W[a:]*sg      # row k: decided at A0 + k hours
    h,m=divmod(late,60); px=np.asarray(P[DEL.index(m)]).astype(float); n=min(len(W),px.shape[0]-1-h); u=np.zeros(px.shape[1]); E=1.; out=np.empty(n); tr=0.; fee=0.; hold=0.
    c=slip+5.5e-4 if cost is None else np.full(len(syms),cost*1e-4)
    for k in range(n):      # at A0 + k + h hours and m minutes: the wish of A0 + k
        p=px[k+h]; ok=np.isfinite(p); v=np.where(ok,u*np.nan_to_num(p),0.); w=W[k]*E; d=w-v; go=ok&((np.abs(d)>.2*np.maximum(np.abs(w),1e-12))|(w==0)|(np.sign(w)!=np.sign(v))); d=np.where(go,d,0.); q=np.abs(d); pay=(q*c).sum(); u=np.where(go&ok,(v+d)/np.where(ok,p,1.),u); E1=E-pay; fee+=pay/E; tr+=q.sum()/E; hold+=np.abs(u*np.nan_to_num(p)).sum()/E
        p2=px[k+h+1]; g=np.isfinite(p2)&ok; pnl=(u[g]*(p2[g]-p[g])).sum(); f=Fd[k+h+1] if k+h+1<len(Fd) else 0*Fd[0]; pnl-=(u*np.nan_to_num(p)*f).sum(); u=np.where(np.isfinite(p2),u,0.); E2=max(E1+pnl,1e-9); out[k]=E2/E-1; E=E2      # the funding of the next full hour is paid on what is held then (m minutes past the hour: held since the last one)
    t=A0+pd.to_timedelta(np.arange(n)+h,"h")+pd.Timedelta(minutes=m); d=(1+pd.Series(out,t)).resample("D").prod()-1; d=d["2025-01-01":"2026-11-30"]; mo=lambda x: np.exp(np.log1p(x.resample("MS").apply(lambda y:(1+y).prod()-1)).mean())-1; e=(1+d).cumprod()
    return j,f"{mo(d):+.1%} a month (2025 {mo(d['2025']):+.1%}, 2026 {mo(d['2026']):+.1%}, Jun-Nov 2026 {mo(d['2026-06':]):+.1%}), Sharpe {d.mean()/d.std()*365.25**.5:.2f}, fall {(e/e.cummax()-1).min():.0%}; trades {tr/n*24:.1f}x a day, holds {hold/n:.1f}x, pays {fee/max(tr,1e-9)*1e4:.1f} bps a trade"
if __name__=="__main__":
    t0=time.time(); Fd=funding(); print("funding",round(time.time()-t0),"s",flush=True)
    Q=np.load(R+"panel.npz",allow_pickle=True); ix={s:i for i,s in enumerate(Q["syms"])}; qv=np.load(R+"h_qv.npy",mmap_mode="r"); a=int((pd.Timestamp("2025-01-01")-pd.Timestamp("2020-01-01")).total_seconds()//3600); adv=np.array([np.nanmedian(np.where(x>0,x,np.nan)) if (x>0).any() else np.nan for x in (np.asarray(qv[a:,ix[s]]).astype(float) for s in syms)])*24*.4; slip=np.clip(3e-4*np.sqrt(1e8/np.maximum(np.nan_to_num(adv,nan=1e6),1e4)),1e-4,50e-4); print("slippage guess, bps: median",round(float(np.median(slip))*1e4,1),flush=True)
    J=[eval(x) for x in sys.argv[1:]]
    with get_context("fork").Pool(3) as Q_:
        for j,s in Q_.imap(run,J): print(f"{j[0][0]:7s} {j[1]:5d} min later, {'taker and slippage' if j[2] is None else str(j[2])+' bps':18s}{' UPSIDE DOWN' if j[3]<0 else ''}",s,flush=True)
    print(round(time.time()-t0),"s")
