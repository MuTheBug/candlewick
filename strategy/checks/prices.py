# prices at so many minutes after each full hour, straight from the raw minutes (nothing of the backtest's own code): [delay][hour, coin]; hour k ends at 2024-12-01 + k hours
import sys, os, numpy as np, pandas as pd; from multiprocessing import Pool
H="data/lim"; A,B=pd.Timestamp("2024-12-01"),pd.Timestamp("2026-12-22"); N=int((B-A).total_seconds()//3600); DEL=(0,2,5,15,30)
def coin(s):
    c=np.full((N+1)*60+60,np.nan,np.float32)
    for m in pd.period_range(A,B,freq="M"):
        f=f"{H}/{s}_{m}.npz"
        if not os.path.exists(f): continue
        x=np.load(f)["x"].reshape(-1,3)[:,2]; a=int((m.start_time-A).total_seconds()//60); k=min(len(x),len(c)-a); n=m.days_in_month*1440; c[a:a+min(k,n)]=x[:min(k,n)]
    c=pd.Series(c).ffill(limit=360).values; at=np.arange(N+1)*60      # minute 0 of the hour that starts at A + k hours; the close of the minute before is the price at that moment
    return s,np.stack([np.where(at+d-1>=0,c[np.maximum(at+d-1,0)],np.nan) for d in DEL])
if __name__=="__main__":
    syms=[str(s) for s in np.load(sys.argv[1],allow_pickle=True)]; P=np.full((len(DEL),N+1,len(syms)),np.nan,np.float32); ix={s:i for i,s in enumerate(syms)}
    with Pool(int(sys.argv[2])) as Q:
        for s,o in Q.imap_unordered(coin,syms,chunksize=4): P[:,:,ix[s]]=o
    np.save("/dev/shm/fr_prices.npy",P); print(P.shape,np.isfinite(P[0]).sum(1)[[0,5000,10000,-1]])
