import numpy as np, pandas as pd
z=np.load("data/s2a_2026-12-22_rows.npz",allow_pickle=True); ti,ci=z["ti"],z["ci"]; sy=[str(s) for s in z["syms"]]; hs=[str(s) for s in np.load("data/new/panel.npz",allow_pickle=True)["syms"]]; at={s:i for i,s in enumerate(hs)}; cj=np.array([at.get(s,-1) for s in sy])[ci]; c=np.asarray(np.load("data/new/h_c.npy",mmap_mode="r")[:],np.float32); b=at["BTCUSDT"]; u=np.unique(ti); u=u[(u>9000)&(u+14<len(c))][::97]; R={k:[] for k in ((0,12),(1,13),(-1,11),(-12,0),(-4,8),(4,16))}; Q=[]
for t in u:
    k=np.where(ti==t)[0]; j=cj[k]; y=z["y12"][k]
    for (a,e) in R:
        if t+e>=len(c) or t+a<0: continue
        m=c[t+e,j]/c[t+a,j]-1; w=np.isfinite(m)&np.isfinite(y)
        if w.sum()>20: R[a,e].append((pd.Series(m[w]).corr(pd.Series(y[w]),method="spearman"),np.corrcoef(np.clip(m[w],-.5,.5),np.clip(y[w],-.5,.5))[0,1]))
    m=c[t+12,j]/c[t,j]-1; bm=c[t+12,b]/c[t,b]-1; w=np.isfinite(m)&np.isfinite(y); Q.append(((m-y)[w].mean(),bm))
print("within the hours, likeness of the stored outcome with the raw move of the coins (rank, plain):",{k:tuple(np.round(np.nanmean(v,0),4)) for k,v in R.items()}); Q=np.array(Q); print("what is taken off on average against bitcoin's own move: likeness",round(np.corrcoef(Q[:,0],Q[:,1])[0,1],3),"slope",round((Q[:,0]*Q[:,1]).sum()/(Q[:,1]**2).sum(),2),"hours",len(u))
