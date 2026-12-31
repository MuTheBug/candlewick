# his point (f): coins that stop trading while they are held. In the test a position whose price is gone earns nothing and is sold at the last price without more cost. How often was that so in 2025-26, how much was held then, and what if each of these positions had lost (shorts and longs alike) 10%, 30% or everything it held?
import sys; sys.argv=["x","none"]
import time, numpy as np, pandas as pd, rounds.k13 as K13, rounds.d1 as D1, checks.fund_time as F; from multiprocessing import get_context
def one(l): seen=[]; h,n,g=D1.small(X,W[l],K13.CAPS[l],200.,"2025-01-01","2026-12-01",look=seen,**(dict(even=.5) if l!="Normal" else {})); return l,np.stack(seen)/200.,np.asarray(h,float)
if __name__=="__main__":
    t0=time.time(); X,p=K13.load(3); G=X["G"]; z=np.load("/dev/shm/fr2_G.npz"); live=z["live"]; W=pd.read_pickle("/dev/shm/fr2_W.pkl"); q=np.load("/dev/shm/fr2_costs.npz"); X["P"]={"limit":(q["b"].astype(float),q["s"].astype(float))}; T=np.where((G["t"]>=pd.Timestamp("2025-01-01"))&(G["t"]<pd.Timestamp("2026-12-01")))[0]; t=pd.DatetimeIndex(G["t"][T]); sy=z["syms"]
    n=len(live); last=np.where(live.any(0),n-1-live[::-1].argmax(0),0); end=pd.DatetimeIndex(z["t"])[last]<"2026-11-30"      # its last hour with trades (December was fetched only for coins still traded)
    with get_context("fork").Pool(3) as Q: R={r[0]:r[1:] for r in Q.imap(one,("Normal","Max","Extreme"))}
    for l,(q,h) in R.items():
        dark=(~live[T])&(q!=0); a=np.abs(q); ends=[(str(sy[j]),pd.DatetimeIndex(z["t"])[last[j]],q[np.searchsorted(T,last[j]),j] if T[0]<=last[j]<=T[-1] else 0.) for j in np.where(end)[0] if T[0]<=last[j]<=T[-1]]; held=[e for e in ends if abs(e[2])>1e-6]; hrs=dark.sum(); y=pd.Series(0.,t)
        runs=dark&~np.vstack([np.zeros((1,dark.shape[1]),bool),dark[:-1]]); amount=(a*runs)[runs]; print(f"{l}: coins that stopped trading for good within the test: {len(ends)}, held in their last hour: {len(held)} ("+", ".join(f"{s.replace('USDT','')} {d:%d %b %y} {v:+.1%}" for s,d,v in sorted(held,key=lambda e:-abs(e[2]))[:6])+f"); held through an hour without a trade: {runs.sum()} times, usually {np.median(amount) if len(amount) else 0:.1%} of the money, at most {amount.max() if len(amount) else 0:.1%}")
        for bad in (.1,.3,1.):
            x=np.array(h); 
            for i,j in zip(*np.nonzero(runs)): x[i]-=bad*a[i,j]
            for s,d,v in held: i=np.searchsorted(T,np.searchsorted(pd.DatetimeIndex(z["t"]),d)); x[min(i,len(x)-1)]-=bad*abs(v)
            print("   "+F.tell(f"each of them loses {bad:.0%}",pd.Series(x,t)))
        print("   "+F.tell("as tested",pd.Series(h,t)))
    U=z["U"]; k=(~live)&U; print("hours in which a coin counts as tradable though nothing traded in it: ",f"{k[T].sum()/U[T].sum():.4%}",round(time.time()-t0),"s")
