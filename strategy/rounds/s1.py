# seventh search, round 1: the same 50 settings on coins with $2-10M a day, and on everything above $2M. -> data/small.npz
import json, sys, numpy as np, bybit_search as B, signals as S, engine as E
from concurrent.futures import ProcessPoolExecutor
C=json.load(open("bybit_configs.json"))["frozen"]
def uni(lo,hi,grow):
    def u(P,n=50,min_age=30,min_adv=None):
        ok=P["tradable"]&P["crypto"][None]&(P["age"]>=min_age)&(P["adv"]>=lo)&(P["adv"]<hi)&np.isfinite(P["close"]); a=np.where(ok,P["adv"],-1.); return ok&((-a).argsort(1).argsort(1)<n*grow)
    return u
def job(a):
    p,(lo,hi,g)=a; S.universe=uni(lo,hi,g); B.init(None); return sum(w for w in (B.build(c) for c in C[p::2]) if w is not None)
if __name__=="__main__":
    J=[(p,k) for k in ((2e6,1e7,1),(2e6,1e13,2)) for p in (0,1)]
    with ProcessPoolExecutor(2) as ex: R=list(ex.map(job,J))
    np.savez_compressed(f"{E.D}/small.npz",small=(R[0]+R[1])/50,wide=(R[2]+R[3])/50)
