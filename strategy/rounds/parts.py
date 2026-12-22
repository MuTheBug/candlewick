# the 50 settings split into their two halves: ranking and trend, full period
import json, numpy as np, bybit_search as B, engine as E
from concurrent.futures import ProcessPoolExecutor
C=json.load(open("bybit_configs.json"))["frozen"]
def job(a):
    p,k=a; B.init(None); return sum(w for w in (B.build({**c,**({"a_trend":0} if k=="xs" else {q:0 for q in c if q.startswith("w_")})}) for c in C[p::2]) if w is not None)
if __name__=="__main__":
    with ProcessPoolExecutor(3) as ex: R=list(ex.map(job,[(p,k) for k in ("xs","tr") for p in (0,1)]))
    np.savez_compressed(f"{E.D}/parts.npz",xs=(R[0]+R[1])/50,tr=(R[2]+R[3])/50)
