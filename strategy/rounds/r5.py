import numpy as np, pandas as pd, overlay as O, dev3 as D, loop as K, engine as E, trades as Tr, multiprocessing as mp
def job(a): t,c,k=a; return t,c,O.run(mult=c,**k)[0]
if __name__=="__main__":
    O.init(None); W={1.:D.W0,**{f:np.load(f"{E.D}/w0_f{f}.npz")["W0"] for f in (.25,.5,.75)}}; W={f:D.fin(w) for f,w in W.items()}
    J=[("current",c,dict(cut=False)) for c in (1.,2.)]+[(f"cut {k}, trend x{f}",c,dict(k=k,x=1.,W=W[f])) for f in (.25,.5,.75,1.) for k in (1.5,2.,2.5,3.) for c in (1.,2.)]+[(f"no cut, trend x{f}",c,dict(cut=False,W=W[f])) for f in (.25,.5,.75) for c in (1.,2.)]
    with mp.get_context("fork").Pool(3) as p: X=p.map(job,J,chunksize=1)
    b=X[0][2]
    for t,c,x in X:
        K.save(t,x,int(c))
        if c==1.: K.line(t,x,b)
    print("-- at 2x costs"); b2=X[1][2]
    for t,c,x in X:
        if c==2. and (t=="current" or "2.0" in t): K.line(t,x,b2)
    print("-- chosen on 2020-07..2024-12 only, by the average month at a 26% fall and by Sharpe; then 2025-01..2026-11"); R={t:K.held(x) for t,c,x in X if c==1.}
    for nm,f in (("month at the same fall",lambda x: K.at(x,K.A,K.B)),("Sharpe",lambda x: K.sr(x[K.A:"2024-12-31"]))):
        o=sorted(R,key=lambda t:-f(R[t]))[:3]; print(nm,"->",[(t,round(f(R[t]),3),"then SR %.2f, %.1f%%/mo"%(K.sr(R[t][K.B:"2026-11-30"]),100*Tr.rep(R[t].values,R[t].index,K.B,K.C)["month"])) for t in o])
    K.check(b); K.spa(b)
