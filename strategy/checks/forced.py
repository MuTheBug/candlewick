# his test: the best shorts are closed by force and the longs stay open 5 minutes. 0.30.0's own positions with $200 in twelve crash hours, minute by minute; a cut costs 2%; an exchange closes an account when 2% margin is left
import pickle, numpy as np, pandas as pd, rounds.b2 as B2
D="data/crash/"; M=pickle.load(open(D+"minutes.pkl","rb")); H={}; [H.update(pickle.load(open(D+f"k13_held_{k}.pkl","rb"))) for k in (1,2,3)]
def event(d,x): a=pd.Timestamp(d).hour*60-1; Z=np.stack([M[s,d[:10]] for s in x.coin],1)[a:a+60]; p=x.p.values.astype(float); c=pd.DataFrame(Z[:,:,3]).ffill().bfill().values; low=np.where(np.isfinite(Z[:,:,2]),Z[:,:,2],c); return c/p-1,low/p-1,x.q.values.astype(float)
for l,k,size in (("Max","Max",1.),("half of Max (about Normal)","Max",.5),("Extreme","Extreme",1.)):
    EV={d:event(d,x[[M.get((c,d[:10])) is not None for c in x.coin]]) for (n,d),x in H.items() if n==k}; oct_=[d for d in EV if d.startswith("2025-10-10")]
    for f in (.5,1.):
        for rule in ("nothing","the same share of every long"):
            o=[]
            for wait in ((0,) if rule=="nothing" else (0,1,2,5,10)):
                X={d:np.array([B2.run(c,lo,q*size,m,f,rule,wait) for m in range(0,len(c)-2)]) for d,(c,lo,q) in EV.items()}; a=np.concatenate(list(X.values())); b=np.concatenate([X[d] for d in oct_]); o.append(f"{wait} min: worst {a.min():.2f}, average {a.mean():.2f}, zero in {np.mean(a==0):.0%} (10 Oct 2025: {np.mean(b==0):.0%})")
            print(f"{l}, {f:.0%} of the shorts closed by force, {'no guard' if rule=='nothing' else 'guard after'} "+" | ".join(o),flush=True)
