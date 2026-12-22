import numpy as np, pandas as pd, overlay as O, dev3 as D, loop as K, multiprocessing as mp
def cap(W,lo,hi=.25,gm=3.):
    lo=np.broadcast_to(lo,W.shape).copy(); lo[:,[D.L["btc"],D.L["eth"]]]=-.25; x=np.clip(W,lo,hi); return x*np.minimum(1,gm/np.maximum(np.abs(x).sum(1,keepdims=True),1e-9))
def raw(vt=.4): L=D.L; return D.S.vol_target(L,D.W0,D.V.net(L,D.W0),vt,max_gross=1e9,max_w=1e9)
def job(a): t,k,c=a; return t,c,O.run(mult=c,**k)[0]
if __name__=="__main__":
    O.init(None); L=D.L; W=O.G["W"]; vol=L["vol"].values; R=raw(); fs=L["fs"].rolling(3,min_periods=1).mean().values; age=D.P["age"]; adv=D.P["adv"]
    def ns(m): x=R.copy(); x[(x<0)&m]=0; return cap(x,-.05)
    V={"current":dict(cut=False)}
    for q in (1.,1.5,2.,3.): V[f"cut shorts {q}"]=dict(k=q,x=1.)
    for q in (1.,1.5,2.): V[f"double longs {q}"]=dict(k=q,x=2.,cut=False)
    for q in (.03,.02,.01): V[f"short cap {q:.0%}"]=dict(cut=False,W=cap(R,-q))
    for q in (.004,.0025,.0015): V[f"short risk cap {q:.2%} of equity a day"]=dict(cut=False,W=cap(R,-np.minimum(.05,q/np.nan_to_num(vol,nan=9.).clip(.01))))
    V["no shorts under 90 days old"]=dict(cut=False,W=ns(age<90)); V["no shorts under 180 days old"]=dict(cut=False,W=ns(age<180)); V["no shorts paying funding"]=dict(cut=False,W=ns(fs<0)); V["no shorts paying > 20%/yr"]=dict(cut=False,W=ns(fs*365<-.2))
    V["no shorts below $30M"]=dict(cut=False,W=ns(adv<3e7)); V["no shorts daily vol > 8%"]=dict(cut=False,W=ns(vol>.08)); V["no alt shorts, BTC/ETH instead"]=dict(cut=False,W=(lambda x: (lambda s: (np.where(x<0,0,x)+np.eye(x.shape[1])[L["btc"]]*s*.5+np.eye(x.shape[1])[L["eth"]]*s*.5))(np.where(x<0,x,0).sum(1,keepdims=True)))(cap(R,-.05)))
    with mp.get_context("fork").Pool(3) as p: X=p.map(job,[(t,k,1.) for t,k in V.items()],chunksize=1)
    b=X[0][2]
    for t,c,x in X: K.save(t,x); K.line(t,x,b)
    K.check(b)
