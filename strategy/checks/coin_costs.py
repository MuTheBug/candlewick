# his first test: what if small and new coins cost what he expects? 0.30.0 with $200, each coin its own price for a trade, fee included. For information: nothing is chosen by it
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.d1 as D1, checks.fund_time as F, limits as L; from multiprocessing import get_context
def one(j): l,c=j; return j,D1.small(X,W[l],K13.CAPS[l],200.,X["A"],X["B"],costs=c,**(dict(even=.5) if l!="Normal" else {}))[0]
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); W=pd.read_pickle("/dev/shm/fr2_W.pkl"); z=np.load("/dev/shm/fr2_costs.npz"); b,s=z["b"].astype(float),z["s"].astype(float); Z=F.zone(G["syms"]); thin=np.nan_to_num(G["adv"])<1e7; slip=np.clip(3e-4*np.sqrt(1e8/np.maximum(np.nan_to_num(G["adv"]),1e4)),1e-4,50e-4); w=(T>="2025-01-01")&(T<"2026-12-01"); j=w&(T>="2026-06-01"); P={"as measured on Bybit":(b,s)}
    _,_,Q=L.run(G,W["Max"],b,s,.2,1); A=np.abs(Q)
    def mean(c,k): q=Q[k]; return float(np.where(q>0,q*c[0][k],-q*c[1][k]).sum()/A[k].sum()*1e4)
    def level(zn,th,other=None):      # moves each group's costs up so that its trades cost so much on average
        x,y=b.copy(),s.copy()
        for m,want in ((Z[None]&np.ones_like(thin),zn),(~Z[None]&thin,th),(~Z[None]&~thin,other)):
            if want is None: continue
            now=float((np.where(Q>0,Q*b,-Q*s)*m)[w].sum()/(A*m)[w].sum()); x=np.where(m,x+want*1e-4-now,x); y=np.where(m,y+want*1e-4-now,y)
        return x,y
    P["his: zone 15, under $10M 10 bps"]=level(15,10); P["his: zone 20, under $10M 10 bps"]=level(20,10); P["his: zone 25, under $10M 10 bps"]=level(25,10); mk=slip+np.where(Z,11e-4,5.5e-4); P["every order at market, slippage guessed"]=(mk,mk); P["half at market, half as measured"]=(.5*(mk+b),.5*(mk+s)); X["P"]=P
    g=lambda m,k: float((np.where(Q>0,Q*b,-Q*s)*m)[k].sum()/(A*m)[k].sum()*1e4); print("as measured, bps a trade: zone",round(g(Z[None]&np.ones_like(thin),w),1),"others under $10M a day",round(g(~Z[None]&thin,w),1),"others",round(g(~Z[None]&~thin,w),1),"| share of what is traded:",[round(float((A*m)[w].sum()/A[w].sum()),2) for m in (Z[None]&np.ones_like(thin),~Z[None]&thin,~Z[None]&~thin)])
    for n,c in P.items(): print(f"   {n}: {mean(c,w):.1f} bps a trade on average, June to November 2026 {mean(c,j):.1f}")
    with get_context("fork").Pool(3) as Q_:
        for (l,c),h in Q_.imap(one,[(l,c) for l in ("Normal","Max") for c in P]): print(F.tell(f"{l:7s}{c}",h),flush=True)
    print(round(time.time()-t0),"s")
