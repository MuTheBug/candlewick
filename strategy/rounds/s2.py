# seventh search, round 1 scored: small coins alone, everything above $2M, and a quarter of the risk added to the book. Guard on.
import numpy as np, overlay as O, dev3 as D, loop as K, engine as E, multiprocessing as mp
from rounds.r1 import cap
def vt(W,t): return D.S.vol_target(D.L,W,D.V.net(D.L,W),t,max_gross=1e9,max_w=1e9)
def job(a): t,k=a; return t,O.run(**k)[0]
if __name__=="__main__":
    O.init(None); z=np.load(f"{E.D}/small.npz"); F=lambda W,t=.4: cap(vt(W,t),-.05); m,s,w=vt(D.W0,.2),vt(z["small"],.2),vt(z["wide"],.2); g=dict(k=2.,x=1.)
    V={"current":dict(cut=False),"cut shorts 2.0":g,"small coins alone":dict(g,W=F(s)),"all above $2M":dict(g,W=F(w)),"book + small coins at a quarter":dict(g,W=F(.75*m+.25*s)),"book + all above $2M at a half":dict(g,W=F(m+w))}
    J=list(V.items())+[(t+" @2x",dict(V[t],mult=2.)) for t in ("current","small coins alone","book + small coins at a quarter")]
    with mp.get_context("fork").Pool(2) as p: X=p.map(job,J,chunksize=1)
    b=X[0][1]
    for t,x in X:
        if "@2x" not in t and t not in ("current","cut shorts 2.0"): K.save(t,x)
        K.line(t,x,b)
    d=dict(X); print("correlation small coins / book", round(np.corrcoef(d["small coins alone"][182:],d["cut shorts 2.0"][182:])[0,1],2))
