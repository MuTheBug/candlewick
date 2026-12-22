# seventh search, rounds 2-4: open interest, crowd positions, perp against spot turnover. Signs fixed in PROTOCOL7.md. Alone by year, then a quarter of the risk in the book. Guard on.
import glob, sys, numpy as np, pandas as pd, overlay as O, dev3 as D, loop as K, engine as E, signals as S, multiprocessing as mp
from rounds.r1 import cap
def vt(W,t): return D.S.vol_target(D.L,W,D.V.net(D.L,W),t,max_gross=1e9,max_w=1e9)
def F(W,t=.4): return cap(vt(W,t),-.05)
def job(a): t,k=a; return t,O.run(**k)[0]
def metrics(L):   # last sample of the day (24:00), known when the book is decided
    ix={s:i for i,s in enumerate(L["syms"])}; T,N=L["close"].shape; di=pd.DatetimeIndex(D.P["dates"]); M=np.full((6,T,N),np.nan)
    for f in glob.glob(f"{E.D}/metrics/*.npz"):
        z=np.load(f); r=di.get_indexer(pd.to_datetime(z["date"])); c=np.array([ix.get(s,-1) for s in z["sym"]]); m=(r>=0)&(c>=0); M[:,r[m],c[m]]=z["v"][m][:,2].T
    M[~(M>0)]=np.nan; return dict(zip(("oi","oiv","tacc","tpos","acc","tak"),(pd.DataFrame(x) for x in M)))
def sigs(which):
    L=D.L; U=np.asarray(S.universe(L,60)); qv=pd.DataFrame(np.where(D.P["qv"]>0,D.P["qv"],np.nan)); q7=qv.rolling(7,min_periods=4).mean(); q30=qv.rolling(30,min_periods=10).mean(); R={}
    if which=="crowd":
        m=metrics(L); lo=np.log(m["oi"]); print("days with data per year", (m["oi"].where(U).notna().sum(1)).groupby(pd.DatetimeIndex(D.P["dates"]).year).mean().round(0).to_dict())
        R["open interest growing faster than turnover"]=-((lo-lo.shift(7))-(np.log(q7)-np.log(q7.shift(7))))
        R["open interest over turnover"]=-(np.log(m["oiv"].rolling(3,min_periods=1).mean())-np.log(q30))
        R["crowd long"]=-np.log(m["acc"]).rolling(3,min_periods=1).mean(); R["top traders against the crowd"]=(np.log(m["tpos"])-np.log(m["acc"])).rolling(3,min_periods=1).mean()
    else:
        z=np.load(f"{E.D}/spot_qv.npz",allow_pickle=True); f={s:i for i,s in enumerate(z["syms"])}; sq=pd.DataFrame(z["qv"][:len(qv)][:,[f[s] for s in L["syms"]]].astype(float)); sq=sq.where(sq>0); s7,s30=(sq.rolling(n,min_periods=n//2).mean() for n in (7,30)); print("coins with spot in the universe per year",(s7.where(U).notna().sum(1)).groupby(pd.DatetimeIndex(D.P["dates"]).year).mean().round(0).to_dict())
        R["perp over spot turnover"]=-(np.log(q7)-np.log(s7)); R["perp over spot turnover rising"]=-((np.log(q7)-np.log(s7))-(np.log(q30)-np.log(s30)))
    return {k:S.xs(L,U,S.zrank(v.values,U).fillna(0).where(U),.2,5,"beta") for k,v in R.items()}
if __name__=="__main__":
    O.init(None); g=dict(k=2.,x=1.); m=vt(D.W0,.2); V={"current":dict(cut=False),"cut shorts 2.0":g}; R=sigs(sys.argv[1]); n=len(R); Z={k:vt(w,.2) for k,w in R.items()}; tot=sum(np.nan_to_num(w) for w in Z.values())
    for k,w in Z.items(): V[f"{k}, alone"]=dict(g,W=F(w))
    for k,w in Z.items(): V[f"book + {k}"]=dict(g,W=F(.75*m+.25*np.nan_to_num(w)))
    V[f"book + all {n} {sys.argv[1]}"]=dict(g,W=F(.75*m+.25*vt(tot,.2)))
    with mp.get_context("fork").Pool(2) as p: X=p.map(job,list(V.items()),chunksize=1)
    b=X[0][1]
    for t,x in X:
        if t not in ("current","cut shorts 2.0"): K.save(t,x)
        K.line(t,x,b)
