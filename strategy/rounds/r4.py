import numpy as np, pandas as pd, overlay as O, dev3 as D, loop as K, engine as E, multiprocessing as mp
def cap(W,lo=-.05,hi=.25,gm=3.):
    lo=np.broadcast_to(lo,W.shape).copy(); lo[:,[D.L["btc"],D.L["eth"]]]=-.25; x=np.clip(W,lo,hi); return x*np.minimum(1,gm/np.maximum(np.abs(x).sum(1,keepdims=True),1e-9))
def vt(W,t): return D.S.vol_target(D.L,W,D.V.net(D.L,W),t,max_gross=1e9,max_w=1e9)
def job(a): t,k=a; return t,O.run(**k)[0]
if __name__=="__main__":
    O.init(None); L=D.L; z=np.load(f"{E.D}/parts.npz"); xs,tr=vt(z["xs"],.2),vt(z["tr"],.2); bt=np.nan_to_num(L["beta"].values,nan=1.); b=L["btc"]; c2=dict(k=2.,x=1.); F=lambda W,t=.4: cap(vt(W,t))
    def hedge(W,q): W=W.copy(); W[:,b]-=q*(np.nan_to_num(W)*bt).sum(1); return W
    V={"current":dict(cut=False)}
    for a in (0,.25,.5,.75,1.,1.5): V[f"cut 2.0, trend weight {a}"]=dict(c2,W=F(xs+a*tr))
    V["cut 2.0, trend only"]=dict(c2,W=F(tr))
    for a,q in ((.5,.5),(.5,1.),(.75,.5),(1.,.5),(1.,1.)): V[f"cut 2.0, trend {a}, ranking hedged {q:.0%}"]=dict(c2,W=F(hedge(xs,q)+a*tr))
    for a in (.5,1.): V[f"cut 2.0, trend {a}, trend by market regime"]=dict(c2,W=F(xs+a*tr*(np.sign(tr.sum(1,keepdims=True))==np.sign(np.nan_to_num(pd.Series(L["lc"].values[:,b] if "lc" in L else np.log(pd.Series(L["close"][:,b]).ffill())).diff(50).values))[:,None])))
    V["cut 2.0, wider coin cap 35%"]=dict(c2,W=cap(vt(D.W0,.4),hi=.35),cap=.35); V["cut 2.0, coin cap 15%"]=dict(c2,W=cap(vt(D.W0,.4),hi=.15)); V["cut 2.0, coin cap 10%"]=dict(c2,W=cap(vt(D.W0,.4),hi=.10))
    with mp.get_context("fork").Pool(3) as p: X=p.map(job,list(V.items()),chunksize=1)
    base=X[0][1]
    for t,x in X: K.save(t,x); K.line(t,x,base)
    K.check(base); K.spa(base)
