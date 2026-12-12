import sys, numpy as np, pandas as pd, warnings
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); sys.path.insert(0, sys.argv[2]); import rh, strategy
d = rh.load(min_dvol=20e6)
W, el, sc = strategy.target_weights(d["c"], d["qv"])
def netcap(W, cap):
    L = W.clip(lower=0); S = W.clip(upper=0)
    lg, sg = L.sum(1), -S.sum(1); net = lg - sg
    fl = pd.Series(1.0, index=W.index); fs = pd.Series(1.0, index=W.index)
    over = net > cap; fl[over] = ((sg + cap) / lg)[over]
    under = net < -cap; fs[under] = ((lg + cap) / sg)[under]
    return L.mul(fl, axis=0) + S.mul(fs, axis=0)
def sl(x, lo, hi=rh.IS_END): return x[(x.index >= pd.Timestamp(lo, tz="UTC")) & (x.index <= hi)]
for cap in [None, 2.0, 1.5, 1.0]:
    X = W if cap is None else netcap(W, cap)
    n, _ = rh.simulate(X, d)
    a, b = rh.stats(sl(n, "2020-04-03")), rh.stats(sl(n, "2022-01-01"))
    print(f"net cap {cap}: IS {a['cagr']*100:5.0f}% Sh {a['sh']:.2f} DD {a['mdd']*100:4.0f}% worst day {sl(n,'2020-04-03').min()*100:4.0f}% | 22-24 {b['cagr']*100:5.0f}% Sh {b['sh']:.2f} DD {b['mdd']*100:4.0f}% | Mar-2020 day {n.min()*100:4.0f}%", flush=True)
