# the funding of the full hour, 0.30.0 with $200: the book is decided at minute 57 and its limit orders work from minute 58 to 13 minutes past. The test charged (and paid) the funding of the full hour on all that was ordered. Right is: only on what was filled before it (checks/fill_times.py: which orders were)
# usage: fund_time.py -> /dev/shm/fr2_costs.npz (what buying and selling costs, the funding put right in it) and the numbers
import os, sys; sys.argv=["x","none"]; os.environ["FUND"]="new"      # the costs as they were for 0.30.0: the funding is put right here, not in rounds/k2.py
import os, json, re, time, numpy as np, pandas as pd, limits as L, rounds.k13 as K13, rounds.k2 as K2, rounds.d1 as D1; from multiprocessing import get_context
core=lambda s: re.sub(r"^(1000000|100000|10000|1000|1M)|(1000000|100000|10000|1000)(?=USDT$)","",str(s))
def zone(syms): F=json.load(open("checks/fee_groups.json")); z={core(s) for m in ("June","August") for s in F[m]["Innovation-Zone"]}; return np.array([core(s) in z for s in syms])
def dear(X,Z):      # what Bybit charges (zone_fees_030.py): the zone's double fees and what its coins cost more on Bybit's own trades, the others +.8 bps
    old=K2.costs(3,57,1)["cost"][0]; new=np.load("/dev/shm/fr_c30_zone.npz")["cost"]; P=[x.copy().astype(float) for x in X["P"]["limit"]]
    for c,q in zip(P,(0,1)): e=new[q][:,Z]-old[q][:,Z]; n=min(len(e),len(c)); c[:n,Z]+=np.where(np.isfinite(e[:n]),e[:n],3.6e-4)
    return tuple(c+np.where(Z,3.6e-4,.8e-4) for c in P)
def right(X,P):      # the funding of the full hour is paid by what is held then: an order filled later has neither paid nor earned it
    M=np.load("/dev/shm/fr2_late.npz")["M"]; pay=X["G"]["pay"]; n=min(M.shape[1],len(pay)); late=np.ones((2,*pay.shape),bool); late[:,:n]=~((M[:,:n]==1)|(M[:,:n]==2)); return P[0]-pay*late[0],P[1]+pay*late[1]
def aside(X,P,least=5e-4):      # as right(), when orders that the funding would run over by `least` and more leave the book for the minute after the full hour (checks/step_aside.py)
    z=np.load("/dev/shm/fr2_aside.npz"); C,E=z["cost"],z["late"]; pay=X["G"]["pay"]; n=min(C.shape[2],len(pay)); o=[]
    for u,s in enumerate((-1.,1.)):
        run=(s*pay[:n]>=least)&np.isfinite(C[0,u,:n])&np.isfinite(C[1,u,:n]); late=np.ones(pay.shape,bool); late[:n]=np.where(run,E[1,u,:n],E[0,u,:n]); c=P[u].copy().astype(float); c[:n]+=np.where(run,C[1,u,:n]-C[0,u,:n],0.); o.append(c+s*pay*late)
    return tuple(o)
def tell(n,h):
    d=(1+pd.Series(h).astype(float)).resample("D").prod()-1; d=d["2025":"2026-11-30"]; m=d.resample("MS").apply(lambda x:(1+x).prod()-1); return f"{n:52s} {D1.month(d):+.1%} a month (2025 {D1.month(d['2025']):+.1%}, 2026 {D1.month(d['2026']):+.1%}, Jun-Nov 2026 {D1.month(d['2026-06':]):+.1%}), Sharpe {D1.sharpe(d):.2f}, fall {D1.fall(d):.0%}, worst month {m.min():+.0%}, won {(m>0).sum()} of {len(m)}"
def books(X,p,levels=("Normal","Max","Extreme")):
    f="/dev/shm/fr2_W.pkl"
    if os.path.exists(f): return pd.read_pickle(f)
    K13._X,K13._p=X,p
    with get_context("fork").Pool(2) as Q: W=dict(Q.imap_unordered(K13.book,list(levels),chunksize=1))
    pd.to_pickle(W,f); return W
def account(j): l,m,c=j; return j,D1.small(X,W[l],K13.CAPS[l],m,X["A"],X["B"],costs=c,**(dict(even=.5) if m<=500 and l!="Normal" else {}))[0]
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; T=pd.DatetimeIndex(G["t"]); Z=zone(G["syms"]); W=books(X,p); print("books",round(time.time()-t0),"s",flush=True); base=X["P"]["limit"]; bybit=dear(X,Z); X["P"]={"as published":base,"funding put right":right(X,base),"as Bybit charges":bybit,"as Bybit charges, funding put right":right(X,bybit),"the same, orders step aside for the funding":aside(X,bybit)}; np.savez("/dev/shm/fr2_costs.npz",b=X["P"]["as Bybit charges, funding put right"][0].astype(np.float32),s=X["P"]["as Bybit charges, funding put right"][1].astype(np.float32))
    M=np.load("/dev/shm/fr2_late.npz")["M"]; w=(T>="2025-01-01")&(T<"2026-12-01")
    for l in ("Normal","Max"):
        _,_,Q=L.run(G,W[l],*base,.2,1); late=[~((M[u]==1)|(M[u]==2)) for u in (0,1)]; n=min(len(M[0]),len(Q)); q=Q[:n]; pay=G["pay"][:n]; e=np.where(q>0,q*pay*late[0][:n],q*pay*late[1][:n]); a=np.abs(q); k=w[:n]; j=k&(T[:n]>=pd.Timestamp("2026-06-01")); print(f"{l}: of what is ordered before a funding {a[k][(pay[k]!=0)&np.where(q[k]>0,late[0][:n][k],late[1][:n][k])].sum()/a[k][pay[k]!=0].sum():.0%} is filled after it; the test gave {-e[k].sum()/a[k].sum()*1e4:+.2f} bps a trade too much (Jun-Nov 2026 {-e[j].sum()/a[j].sum()*1e4:+.2f}); all funding of the hour on new orders {-(q*pay)[k].sum()/a[k].sum()*1e4:+.2f} bps a trade",flush=True)
    with get_context("fork").Pool(3) as Q:
        for (l,m,c),h in Q.imap(account,[(l,200.,c) for l in ("Normal","Max","Extreme") for c in X["P"]]): print(tell(f"{l:8s}${m:.0f} {c}",h),flush=True)
    print(round(time.time()-t0),"s")
