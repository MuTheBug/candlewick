# ninth search: every sleeve alone on the building years, 2020-07..2023-12, at 20% volatility
import numpy as np, pandas as pd, sleeves as Sl, old as O
z,X=Sl.load("2024-01-01"); i=pd.date_range("2020-01-02",periods=len(z["net"])); N,G=(pd.DataFrame(z[k],i,z["names"])["2020-07-01":"2023-12-31"] for k in ("net","gross")); tn=[float(np.abs(np.diff(np.asarray(x),axis=0)).sum(1)[180:].mean()) for x in X]
print(f"{'':28s} before / after costs  by year (after)      turnover  days held"); 
for f in Sl.FAM:
    print("--",f)
    for k,n in enumerate(z["names"]):
        if z["fam"][k]!=f: continue
        x=N[n]; print(f"{n:28s} {O.sr(G[n]):+.2f} / {O.sr(x):+.2f}   "+" ".join(f"{O.sr(x[str(y)]):+5.1f}" for y in range(2020,2024))+f"   {tn[k]:.2f}  {int((x!=0).sum())}")
C=N.corr().values; print("mean correlation between sleeves",round(float(C[np.triu_indices(len(C),1)].mean()),3),"| within families",{f:round(float(C[np.ix_(z['fam']==f,z['fam']==f)][np.triu_indices((z['fam']==f).sum(),1)].mean()),2) for f in Sl.FAM})
