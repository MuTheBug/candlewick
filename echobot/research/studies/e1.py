import sys, numpy as np, pandas as pd
sys.path.insert(0, sys.argv[1]); import rh
d = rh.load(); c, ret, elig = d["c"], d["ret"], d["elig"]
def strength(lbs, k=2.0, svol=30):
    vol = ret.rolling(svol, min_periods=svol // 2).std()
    return sum(np.tanh(k * c.pct_change(L) / (vol * np.sqrt(L))) for L in lbs) / len(lbs)
def trend(lbs=(15, 30, 60, 90), k=2.0, svol=30, ivl=15, spans=(5, 10, 15), top=10, side=0):
    sig = strength(lbs, k, svol)
    if side > 0: sig = sig.clip(lower=0)
    if side < 0: sig = sig.clip(upper=0)
    w = rh.normalize((sig * rh.inv_vol(ret, ivl)).where(elig, 0.0))
    return rh.concentrate(rh.ema_ens(w, spans), top)
def run(label, **kw):
    W = rh.vol_target(trend(**kw), d, 0.40) * 2.0
    W = W.clip(-3, 3)
    g = W.abs().sum(1); W = W.mul((3.0 / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)   # gross cap 3
    net, turn = rh.simulate(W, d)
    rh.report(net, label + f" (turn {turn.mean():.2f})", years=(label == "baseline A"))
run("baseline A")
for lbs in [(5, 10, 20, 40), (10, 20, 40, 80), (20, 40, 80, 160), (5, 15, 30, 60, 90, 120), (30, 60, 90, 120)]:
    run(f"lookbacks {lbs}", lbs=lbs)
for k in [1.0, 3.0]: run(f"k {k}", k=k)
for top in [5, 20, 40, 0]: run(f"top {top or 'all'}", top=top)
for sp in [(), (3, 5, 8), (10, 20, 30)]: run(f"spans {sp}", spans=sp)
for ivl in [30, 60]: run(f"inv-vol lookback {ivl}", ivl=ivl)
run("long side only", side=1); run("short side only", side=-1)
