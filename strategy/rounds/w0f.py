# the 50 settings as they are, only their trend weight multiplied by f -> data/w0_f<f>.npz
import json, sys, numpy as np, bybit_search as B, engine as E
from concurrent.futures import ProcessPoolExecutor
C=json.load(open("bybit_configs.json"))["frozen"]; FS=(.25,.5,.75)
def job(p):
    B.init(None); o=[0]*len(FS)
    for c in C[p::4]:
        for i,f in enumerate(FS): o[i]=o[i]+B.build({**c,"a_trend":c["a_trend"]*f})
    return o
if __name__=="__main__":
    with ProcessPoolExecutor(4) as ex: R=list(ex.map(job,range(4)))
    for i,f in enumerate(FS): np.savez_compressed(f"{E.D}/w0_f{f}.npz",W0=sum(r[i] for r in R)/50)
    print("mean trend weight now",np.mean([c["a_trend"] for c in C]))
