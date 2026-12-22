# finished books for days that end at 08:00 and 16:00, trend weight x1 and x0.5 -> data/off_{8,16}.npz
import sys, numpy as np, roll as R, bybit_search as B, engine as E
from concurrent.futures import ProcessPoolExecutor
def job(a):
    off,p=a; R.init("2026-12-02",off); return [sum(B.build({**c,"a_trend":c["a_trend"]*f}) for c in R.C[p::2])/50 for f in (1.,.5)]
if __name__=="__main__":
    with ProcessPoolExecutor(4) as ex: Z=list(ex.map(job,[(8,0),(8,1),(16,0),(16,1)]))
    for i,off in enumerate((8,16)):
        R.init("2026-12-02",off); P,L=B.P,B.L; w=[Z[2*i][q]+Z[2*i+1][q] for q in (0,1)]
        np.savez(f"{E.D}/off_{off}.npz",syms=P["syms"],vol=L["vol"].values,adv=P["adv"],W1=R.finish(L,w[0],.4,True,False),W5=R.finish(L,w[1],.4,True,False)); print(off,w[0].shape)
