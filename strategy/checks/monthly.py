# does staying fresh really earn that much? The bot learns every four hours; here instead the same single 12-hour model is fitted anew every month on what had ended by then, by new code without any of the bot's learning
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, lightgbm as lgb, rounds.z21 as Z21; from multiprocessing import get_context
t0=time.time(); say=lambda *a: print(*a,round(time.time()-t0),"s",flush=True); T0=pd.Timestamp("2020-01-01"); row=lambda d:int((pd.Timestamp(d)-T0).total_seconds()//3600)-1; H=12
T=Z21.table(0); ti=np.asarray(T[0]); z=np.load("data/s2a_2026-12-22_rows.npz",allow_pickle=True); ci=z["ci"]; lab=np.clip(z[f"y{H}"]/(z["vol"]*H**.5),-4,4); rng=np.random.default_rng(5); ok=np.where(np.isfinite(lab)&(ti<row("2026-12-01")))[0]; k=np.sort(rng.choice(ok,1000000,replace=False)); X=np.empty((len(k),211),np.float32)
for a in range(0,len(k),50000): X[a:a+50000]=Z21.some(T,k[a:a+50000])
say("sample",len(k)); D=list(pd.date_range("2025-01-01","2026-12-01",freq="MS")); P={**Z21.PAR,"num_threads":2,"max_bin":63}
def one(m):
    a,b=row(D[m]),row(D[m+1]); u=np.where(ti[k]+H+2<a)[0]; M=lgb.train(P,lgb.Dataset(X[u],lab[k[u]],params=P),200); n=np.where((ti>=a)&(ti<b))[0]; return m,len(u),n,np.concatenate([M.predict(Z21.some(T,n[i:i+50000]),num_threads=2) for i in range(0,len(n),50000)]).astype(np.float32)
o=np.full(len(ti),np.nan,np.float32)
with get_context("fork").Pool(2) as Q:
    for m,u,n,p in Q.imap_unordered(one,range(23)): o[n]=p; say(D[m].date(),"learned from",u)
n=np.where(np.isfinite(o))[0]; np.savez("/dev/shm/fr_refit2.npz",t=ti[n],c=ci[n],syms=z["syms"],fresh=o[n],stored=np.load("data/z10a_2026-12-22_qm_y12.npy")[n] if __import__("os").path.exists("data/z10a_2026-12-22_qm_y12.npy") else o[n]); say("done")
