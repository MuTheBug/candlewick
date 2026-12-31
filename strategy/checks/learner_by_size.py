# "your own learner breaks the big coins": the same models of January 2025 left as they were, and learning every fourth hour as the app does; models of January 2026; models fitted anew every month. Rank correlation of each with the next 12 hours, among coins of like size (turnover on Bybit's scale)
# usage: learner_by_size.py (forecasts and prices of the full hour)
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, rounds.z33 as Z, rounds.z41 as Z41, rounds.a19 as A19, rounds.a22 as A22, rounds.g4 as G4; from multiprocessing import get_context
CLASS=("under $3M a day","$3M to $10M","$10M to $30M","over $30M"); OLD=dict(trees="0:4",nets="0",jump="0:4")
def ranks(x): o=np.argsort(np.argsort(x)).astype(float); return o-o.mean()
def hours(k):      # -> [hour, version, class]
    o=np.full((len(k),len(P),len(CLASS)),np.nan)
    for i,t in enumerate(k):
        y=pf[t+12]/pf[t]-1; ok=np.isfinite(y)&U[t]&np.all([np.isfinite(p[t]) for p in P.values()],0)
        for j in range(len(CLASS)):
            m=ok&(kind[t]==j)
            if m.sum()<8: continue
            b=ranks(y[m]); bb=(b*b).sum()
            for v,p in enumerate(P.values()): a=ranks(p[t][m]); o[i,v,j]=(a*b).sum()/max(np.sqrt((a*a).sum()*bb),1e-12)
    return o
def show(k,R,cuts):
    print(f"{'':44s}"+"".join(f"{n:>22s}" for n in CLASS))
    for a,b in cuts:
        w=(T[k]>=a)&(T[k]<b); S={v:R[w][:,i] for i,v in enumerate(P)}; base=S[list(P)[0]]
        for v,x in S.items():
            s=f"{a}..{b} {v:27s}"
            for j in range(len(CLASS)):
                q=pd.Series(x[:,j],T[k][w]).resample("5D").mean().dropna(); d=pd.Series(x[:,j]-base[:,j],T[k][w]).resample("5D").mean().dropna(); s+=f"{q.mean():+.3f} ({d.mean():+.3f}+-{d.std()/len(d)**.5:.3f})".rjust(22)
            print(s,flush=True)
if __name__=="__main__":
    t0=time.time()
    for part,years,cuts in ((3,None,(("2025-01","2025-07"),("2025-07","2026-01"),("2026-01","2026-06"),("2026-06","2026-12"))),(1,(2022,2023),(("2022-01","2023-01"),("2023-01","2024-01"))),(2,(2024,),(("2024-01","2025-01"),))):
        X=Z.load(part); G=X["G"]; T=pd.DatetimeIndex(G["t"]); fresh=Z.forecast(X,Z41.FROZEN["mix"])
        if part==3: X["B"]="2026-12-01"; P={"as it was in January 2025":A19.forecast(X,A19.AGES[1],OLD,False,fresh),"learning since (the app)":A19.forecast(X,A19.AGES[1],A22.APP,False,fresh),"January 2026, as it was":A19.forecast(X,A19.AGES[0],OLD,False,fresh),"fitted anew every month":fresh}
        else: P={"as it was in January":G4.learning(X,fresh,years,OLD),"learning since (the app)":G4.learning(X,fresh,years,A22.APP),"fitted anew every month":fresh}
        pf=G["pf"].astype(float); U=G["U"]; kind=np.digitize(np.nan_to_num(G["adv"]),(3e6,1e7,3e7)); k=np.where((T>=cuts[0][0])&(T<cuts[-1][1]))[0]; k=k[k+12<len(T)][::2]
        with get_context("fork").Pool(3) as Q: R=np.concatenate(Q.map(hours,np.array_split(k,24)))
        print("coins at a time: "+", ".join(f"{n} {((kind[k]==j)&U[k]).sum(1).mean():.0f}" for j,n in enumerate(CLASS)),round(time.time()-t0),"s",flush=True); show(k,R,cuts)
    print(round(time.time()-t0),"s")
