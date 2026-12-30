# do the lessons see the future? One tree model and one network learn from January to March 2025; all outcomes that end after 1 March are replaced by garbage; what they know at any hour up to 1 March must not change by a single bit
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, lightgbm as lgb, second_fit as SF, learn3 as L3, rounds.a11 as A11, rounds.a12 as A12, rounds.a13 as A13, rounds.z21 as Z21, rounds.k7 as K7
t0=time.time(); H=K7.Fourth(2025,8,2025); n=int(np.searchsorted(H.ti,SF.row("2025-04-01"))); ti=H.ti[:n]; X=np.concatenate([Z21.some(H.T[0],H.at[i:min(i+50000,n)]) for i in range(0,n,50000)]).astype(np.float32); cut=SF.row("2025-03-01"); rng=np.random.default_rng(0)
def garbage(y,h): z=y.copy(); w=ti+h>cut; z[w]=rng.normal(0,3,w.sum()); return z      # the outcome of row t over h hours ends with row t + h
Y={h:H.closes(h)[:n].astype(np.float64) for h in (8,12,24)}; c=np.load("data/new/h_c.npy",mmap_mode="r")
m=lgb.Booster(model_file=K7.tree(2025,"qm12",12)); v=A11.values(m); v=v[:,:int(np.nonzero((v!=0).any(0))[0].max())+1]; L=K7.leaves(m,X); s=int(np.searchsorted(ti,H.first-14)); N=len(np.unique(ti)); R=[]
for y in (Y[12],garbage(Y[12],12)): O=np.zeros((N,*v.shape),np.float32); hrs=K7.taught(L,ti,np.nan_to_num(y),np.isfinite(y),v,1e-5,.1,s,O); R.append(O)
known=hrs+12+2; a=known<=cut; print("tree model:",len(hrs),"lessons, known by 1 March:",int(a.sum()),"identical:",bool((R[0][:len(hrs)][a]==R[1][:len(hrs)][a]).all()),"| later ones differ:",bool((R[0][:len(hrs)][~a]!=R[1][:len(hrs)][~a]).any()),"| lessons did change the model:",bool((R[0][a.sum()-1]!=v.astype(np.float32)).any()),round(time.time()-t0),"s",flush=True)
nets=K7.nets_of(2025); sd=nets[0]["sd"]; ix=[SF.HS.index(h) for h in (8,12,24)]; u,at=np.unique(ti,return_index=True); at=np.r_[at,n]; Q=np.concatenate([A12.shaped(X[at[a]:at[min(a+500,len(u))]],at[a:min(a+500,len(u))+1]-at[a],nets[0]) for a in range(0,len(u),500)]); w={int(t):slice(at[q],at[q+1]) for q,t in enumerate(u)}; go=[int(t) for t in u if t>=H.first and t-28>=u[0]]; K=K7.KEYS; out=[]
for bad in (False,True):
    y=np.stack([(garbage(Y[h],h) if bad else Y[h])/sd[j] for h,j in zip((8,12,24),ix)],1); p={k:np.asarray(nets[0][k][:,ix] if k=="c" else nets[0][k][ix] if k=="cb" else nets[0][k],float) for k in K}; st=dict(k=0,m={k:np.zeros_like(x) for k,x in p.items()},v={k:np.zeros_like(x) for k,x in p.items()}); o=[]
    for t in go:
        j=w.get(t-28); j is not None and np.isfinite(y[j]).sum()>=L3.FEW*3 and L3.lesson(p,st,Q[j].astype(float),y[j]); o.append(np.concatenate([p[k].ravel() for k in K])[::97].copy())
    out.append(np.array(o))
g=np.array(go)<=cut; print("network:",len(go),"lessons, known by 1 March:",int(g.sum()),"identical:",bool((out[0][g]==out[1][g]).all()),"| later ones differ:",bool((out[0][~g]!=out[1][~g]).any()),round(time.time()-t0),"s")
