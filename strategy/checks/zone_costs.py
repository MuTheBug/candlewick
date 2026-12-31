# what 0.30.0's orders cost in the coins of Bybit's dear zone with that zone's fees (4 bps maker, 11 bps taker), minute by minute as in the test (rounds/a6.py) -> /dev/shm/fr_c30_zone.npz; needs /dev/shm/fr2_G.npz (the light copy of the tables)
import sys; sys.argv=["x","none"]
import json, re, time, numpy as np, pandas as pd, limits as L, rounds.a6 as A6; from multiprocessing import get_context
t0=time.time(); z=np.load("/dev/shm/fr2_G.npz"); S=[str(s) for s in z["syms"]]; F=json.load(open("checks/fee_groups.json")); core=lambda s: re.sub(r"^(1000000|100000|10000|1000|1M)|(1000000|100000|10000|1000)(?=USDT$)","",s); D={core(s) for m in ("June","August") for s in F[m]["Innovation-Zone"]}; Z=np.array([core(s) in D for s in S]); T=pd.DatetimeIndex(z["t"]); L.MAKER,L.TAKER=4e-4,11e-4; A6._S={3:(T[0],int(np.searchsorted(T,pd.Timestamp("2025-01-01"))),len(T),(z["cost"]-5.5e-4).astype(np.float32))}; C=np.full((2,len(T),len(S)),np.nan,np.float32)
J=[(3,s,i,str(m),[57],1,15) for m in pd.period_range("2025-01","2026-12",freq="M") for i,s in enumerate(S) if Z[i]]
with get_context("fork").Pool(2) as Q:
    for r in Q.imap_unordered(A6._one,J,chunksize=20):
        if r is not None: i,t,pf,c=r; C[:,t,i]=c[0,:,:,0]
np.savez("/dev/shm/fr_c30_zone.npz",cost=C); np.savez("/dev/shm/fr_zone.npz",Z=Z); print(Z.sum(),"coins of the zone,",int(np.isfinite(C[0]).sum()),"hours, a buy costs",round(float(np.nanmean(C[0]))*1e4,2),"bps on average",round(time.time()-t0),"s")
