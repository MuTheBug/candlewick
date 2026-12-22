# the 01:00 trades as resting orders: at the 01:00 price (or a bit better), filled only if the price goes through by `thr`; what is left after M hours is taken at the market
import numpy as np, pandas as pd, overlay as O, dev3 as D, loop as K, engine as E, multiprocessing as mp
CB={}
def costs(M,better,thr,mult):
    P=D.P; full={s:i for i,s in enumerate(np.load(f"{E.D}/panel.npz",allow_pickle=True)["syms"])}; j=[full[s] for s in P["syms"]]; T,N=P["close"].shape; c,h,l=(np.load(f"{E.D}/h_{q}.npy",mmap_mode="r") for q in "chl"); tk=(E.FEE+P["slip"])*mult; mk=2e-4*mult; b=np.zeros((T,N)); s=np.zeros((T,N)); fb=np.zeros((T,N),bool); fs=fb.copy()
    for t in range(T-2):
        e=(t+1)*24; x=np.asarray(c[e:e+M+1])[:,j].astype(float); lo=np.nanmin(np.asarray(l[e+1:e+M+1])[:,j],0); hi=np.nanmax(np.asarray(h[e+1:e+M+1])[:,j],0); x=pd.DataFrame(x).ffill().values; ex=x[0]; end=x[-1]/ex-1; off=better*D.L["vol"].values[t]
        fb[t]=lo<ex*(1-off)*(1-thr); fs[t]=hi>ex*(1+off)*(1+thr)
        b[t]=np.where(fb[t],-off+mk,end+tk[t]); s[t]=np.where(fs[t],-off+mk,-end+tk[t])
    b[-2:]=s[-2:]=tk[-2:]; return np.nan_to_num(b,nan=.01),np.nan_to_num(s,nan=.01),fb,fs
def job(a):
    t,cut,m,q=a; k=dict(k=2.,x=1.) if cut else dict(cut=False); fr=""
    if q: b,s,fb,fs=costs(*q,m); u=np.asarray(O.G["U"]); fr=f"filled {fb[u].mean():.0%}/{fs[u].mean():.0%}"; k["cbs"]=(b,s)
    return t,m,fr,O.run(mult=m,**k)[0]
if __name__=="__main__":
    O.init(None); Q=[("current",False,m,None) for m in (1.,2.)]+[(f"{'cut 2.0, ' if cut else ''}resting {M}h, {better} vol better, through {thr*1e4:.0f}bp",cut,m,(M,better,thr)) for cut,M,better,thr,m in ((0,1,0,5e-4,1.),(0,2,0,5e-4,1.),(0,2,0,5e-4,2.),(0,2,0,2e-3,1.),(0,2,.05,5e-4,1.),(0,2,.1,5e-4,1.),(1,2,0,5e-4,1.),(1,2,0,5e-4,2.),(1,2,.05,5e-4,1.))]
    with mp.get_context("fork").Pool(3) as p: X=p.map(job,Q,chunksize=1)
    b={m:x for t,m,_,x in X if t=="current"}
    for t,m,fr,x in X: K.save(t,x,int(m)); K.line(f"{t}{' [2x costs]' if m>1 else ''}",x,b[m]); print("     ",fr) if fr else None
    K.check(b[1.]); K.spa(b[1.])
