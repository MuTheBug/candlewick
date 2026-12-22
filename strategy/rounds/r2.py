import sys, numpy as np, pandas as pd, overlay as O, dev3 as D, loop as K, multiprocessing as mp, roll
def cap(W,lo=-.05,hi=.25,gm=3.):
    lo=np.broadcast_to(lo,W.shape).copy(); lo[:,[D.L["btc"],D.L["eth"]]]=-.25; x=np.clip(W,lo,hi); return x*np.minimum(1,gm/np.maximum(np.abs(x).sum(1,keepdims=True),1e-9))
def job(a): t,k=a; return t,O.run(**k)[0]
if __name__=="__main__":
    O.init(None); L=D.L; W=O.G["W"]; vol=L["vol"].values; R=D.S.vol_target(L,D.W0,D.V.net(L,D.W0),.4,max_gross=1e9,max_w=1e9); c2=dict(k=2.,x=1.); N=W.shape[1]; b,e=L["btc"],L["eth"]
    V={"current":dict(cut=False),"cut 2.0":dict(c2)}
    V["cut 2.5"]=dict(k=2.5,x=1.); V["cut 2.0, filled at once"]=dict(c2,delay=0); V["cut 2.0, filled 3 h later"]=dict(c2,delay=3); V["cut 2.0, 5x cost of the cut"]=dict(c2,slip=5.)
    for q in (.0025,.005,.01): V[f"cut at a loss of {q:.2%} of equity"]=dict(eq=q,x=1.)
    for q in (3.,5.): V[f"stop longs {q:.0f}, no short cut"]=dict(cut=False,lstop=q)
    V["cut 2.0 + short risk cap 0.4%"]=dict(c2,W=cap(R,-np.minimum(.05,.004/np.nan_to_num(vol,nan=9.).clip(.01)))); V["cut 2.0 + short cap 7.5%"]=dict(c2,W=cap(R,-.075)); V["cut 2.0 + short cap 10%"]=dict(c2,W=cap(R,-.10))
    V["cut 2.0 + band 10%"]=dict(c2,band=.1); V["cut 2.0 + band 40%"]=dict(c2,band=.4); V["cut 2.0 + size by funding spread"]=dict(c2,W=cap(R*roll.boost(L)[:,None]))
    for q in (.7,1.3): V[f"cut 2.0 + shorts x{q}"]=dict(c2,W=cap(np.where(R<0,R*q,R),-.05*max(q,1)))
    beta=L["beta"].values if "beta" in L else None
    if beta is not None:
        nb=(np.nan_to_num(R)*np.nan_to_num(beta,nan=1.)).sum(1)
        for q in (.5,1.): x=R.copy(); x[:,b]-=q*nb; V[f"cut 2.0 + {q:.0%} of market exposure hedged"]=dict(c2,W=cap(x))
    rn=pd.DataFrame(D.V.net(L,D.W0))
    for h in (10,30,120):
        s=(rn[0].ewm(halflife=h,min_periods=30).std().shift(1)*365**.5).values; V[f"cut 2.0 + risk measured over ~{h}d"]=dict(c2,W=cap(np.nan_to_num(D.W0*np.minimum(.4/np.maximum(np.nan_to_num(s,nan=9.),.02),1e3)[:,None])))
    with mp.get_context("fork").Pool(3) as p: X=p.map(job,list(V.items()),chunksize=1)
    base=X[0][1]
    for t,x in X: K.save(t,x); K.line(t,x,base)
    K.check(base); K.spa(base)
