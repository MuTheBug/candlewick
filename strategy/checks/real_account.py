# an account of $200 whose money is not put back to $200 every hour (his point 5): profits stay in, losses stay out, sizes follow the money that is there, Bybit's smallest order bites harder after a fall. Started on the first of every month, 90 days each, beside the test's way (money put back every hour) on the same days. Costs as Bybit charges, funding put right (fund_time.py)
import sys; ARG=sys.argv[1:]; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.d1 as D1; from multiprocessing import get_context
Q=D1.Q
STEP=dict(BNB=.01,SOL=.1,LTC=.1,BCH=.1,XMR=.01,ZEC=.1,AAVE=.01,TAO=.01,COMP=.01,MKR=.001,GMX=.01,BSV=.1,QNT=.1,TRB=.01,KSM=.1,YFI=.0001,ILV=.01)      # order steps of other dear coins, guessed on the coarse side (the real ones: checks/on_the_server.py)
def live(G,W,cb,cs,k,money,a,b,even,steps=False):      # d1.small with the money that is there
    T=np.where((G["t"]>=a)&(G["t"]<b))[0]; N=W.shape[1]; lot=np.zeros(N); lot[G["btc"]],lot[G["eth"]]=.001,.01; [lot.__setitem__(i,STEP[str(x)[:-4]]) for i,x in enumerate(G["syms"]) if steps and str(x)[:-4] in STEP]; q=np.zeros(N); eq=money; out=[]
    for t in T:
        px,mn=Q.orders(G,t,lot); w=np.where(np.isfinite(G["pf"][t]),np.nan_to_num(W[t]),0.); g=D1.pick(w,eq,mn,lot>0,k,q); d=g-q; grow=np.abs(g)>np.abs(q); same=(q!=0)&(np.sign(q)==np.sign(g)); far=np.abs(d)>.2*np.abs(g); go=np.where(g==0,q!=0,np.where(~same,True,far&(np.abs(d)>=mn)))
        new=np.where(go,np.where(lot>0,np.sign(g)*np.floor(np.abs(g)/np.maximum(lot*px,1e-9)+1e-6)*lot*px,g),q)
        if even and eq<=500: new=D1.fill(new,q,g,mn,go,same,even,False,lot*px)
        e=new-q; c=np.where(e>0,e*cb[t],-e*cs[t]).sum(); eq+=(new*(G["r"][t]-G["pay"][t])).sum()-c; out.append(eq); q=new*(1+G["r"][t])
        if eq<10: out+= [eq]*(len(T)-len(out)); break
    return pd.Series(out,G["t"][T])
def one(j):
    l,a,m=j; b=str((pd.Timestamp(a)+pd.Timedelta(days=90)).date()); k=dict(even=.5) if l!="Normal" else {}; x=live(G,W[l],C[0],C[1],K13.CAPS[l],m,a,b,.5 if l!="Normal" else 0.); h=pd.Series(D1.small({"G":G,"P":{"limit":C}},W[l],K13.CAPS[l],m,a,b,**k)[0]).astype(float); y=m*(1+h).cumprod(); return l,a,m,x,y,live(G,W[l],C[0],C[1],K13.CAPS[l],m,a,b,.5 if l!="Normal" else 0.,True)
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; z=np.load("/dev/shm/fr2_costs.npz"); C=(z["b"].astype(float),z["s"].astype(float)); W=pd.read_pickle("/dev/shm/fr2_W.pkl"); S=[str(d.date()) for d in pd.date_range("2025-01-01","2026-09-01",freq="MS")]; O={}
    with get_context("fork").Pool(3) as P:
        for l,a,m,x,y,s in P.imap(one,[(l,a,200.) for l in ("Normal","Max","Extreme") for a in S]): O.setdefault(l,[]).append((a,x,y,s))
    pd.to_pickle(O,"/dev/shm/fr2_live.pkl")
    for l,v in O.items():
        e=np.array([x.iloc[-1] for a,x,y,s in v]); f=np.array([y.iloc[-1] for a,x,y,s in v]); u=np.array([s.iloc[-1] for a,x,y,s in v]); lo=np.array([x.min() for a,x,y,s in v]); g=lambda s:(s/np.maximum(s.cummax(),200)-1).min(); print(f"{l}: $200 after 90 days, started on the 1st of 21 months: middle ${np.median(e):,.0f} (the test's way ${np.median(f):,.0f}), with coarser order steps ${np.median(u):,.0f}, worst ${e.min():,.0f} (${f.min():,.0f}, ${u.min():,.0f}); lowest on the way: middle ${np.median(lo):,.0f}, worst ${lo.min():,.0f}; worst fall {min(g(x) for a,x,y,s in v):.0%} ({min(g(y) for a,x,y,s in v):.0%}); starts since June 2026: "+", ".join(f"{a[:7]} ${x.iloc[-1]:,.0f} (${y.iloc[-1]:,.0f})" for a,x,y,s in v if a>="2026-06"),flush=True)
    print(round(time.time()-t0),"s")
