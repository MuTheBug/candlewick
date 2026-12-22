# ninth search: no sleeve may change when later days are cut off. Needs sleeves.py run with both ends.   usage: u0.py EARLY LATE
import sys, numpy as np, sleeves as Sl
(a,X),(b,Y)=Sl.load(sys.argv[1]),Sl.load(sys.argv[2]); ia={s:i for i,s in enumerate(b["syms"])}; j=[ia[s] for s in a["syms"]]; T=X.shape[1]; bad=[]; assert list(a["names"])==list(b["names"])
for k,n in enumerate(a["names"]):
    d=np.abs(np.asarray(X[k])-np.asarray(Y[k][:T][:,j])); m=float(d.max()); o=float(np.abs(np.asarray(Y[k][:T])).sum()-np.abs(np.asarray(Y[k][:T][:,j])).sum())
    if m>1e-6 or abs(o)>1e-3: bad.append((n,round(m,5),str(np.datetime64("2020-01-01")+int(np.argmax(d.max(1)>1e-6))),round(o,4)))
print("days compared",T,"| sleeves that change when later days are cut off:",bad or "none")
