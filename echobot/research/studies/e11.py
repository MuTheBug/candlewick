import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); import rh
d = rh.load(min_dvol=20e6); c, ret, elig = d["c"], d["ret"], d["elig"]
v = ret.rolling(30, min_periods=15).std()
S = sum(np.tanh(2.5 * c.pct_change(L) / (v * np.sqrt(L))) for L in (7, 14, 28, 56)) / 4
ivm = sum(rh.inv_vol(ret, L) for L in [10, 15, 20, 30]) / 4
T = rh.concentrate(rh.ema_ens(rh.normalize((S * ivm).where(elig, 0.0)), (3, 5, 8)), 8).fillna(0.0)
base = rh.vol_target(T, d, 1.0, cap=10.0)   # scaled to 100% vol, cap later
H = (d["h"] / c.shift(1) - 1).reindex_like(T); Lo = (d["l"] / c.shift(1) - 1).reindex_like(T)
def fin(tv, cap):
    W = base * tv
    g = W.abs().sum(1); return W.mul((cap / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
IS0, IS1 = pd.Timestamp("2020-04-03", tz="UTC"), rh.IS_END
def sl(x, lo, hi=IS1): return x[(x.index >= pd.Timestamp(lo, tz="UTC")) & (x.index <= hi)]
def dd_overlay(W, mode, p):
    """Scale weights by a function of the strategy's own drawdown (known at decision time)."""
    n0, _ = rh.simulate(W, d); R = n0.to_numpy(); Wv = W.to_numpy().copy()
    eq, peak, out = 1.0, 1.0, np.zeros(len(R)); sc_prev = 1.0
    for i in range(len(R)):
        eq *= 1 + sc_prev * R[i]; peak = max(peak, eq); dd = eq / peak - 1
        if mode == "linear": sc = max(p[1], 1 + dd / p[0])
        elif mode == "breaker": sc = 0.0 if dd <= -p[0] else 1.0   # no latch: re-enters as soon as dd recovers (impossible when flat -> latch)
        else: sc = 1.0
        out[i] = sc_prev; sc_prev = sc
    return W.mul(pd.Series(np.r_[out[1:], sc_prev], index=W.index), axis=0)
W = fin(0.8, 3.0)
for nm, mode, p in [("none", "none", None), ("linear 1+dd/0.8 floor .3", "linear", (0.8, 0.3)), ("linear 1+dd/0.6 floor .3", "linear", (0.6, 0.3)),
                    ("linear 1+dd/1.0 floor .5", "linear", (1.0, 0.5))]:
    n, _ = rh.simulate(dd_overlay(W, mode, p), d)
    a, b = rh.stats(sl(n, "2020-04-03")), rh.stats(sl(n, "2022-01-01"))
    print(f"{nm:<28} IS {a['cagr']*100:5.0f}% {a['mdd']*100:4.0f}% Sh {a['sh']:.2f} | 22-24 {b['cagr']*100:5.0f}% {b['mdd']*100:4.0f}% Sh {b['sh']:.2f}", flush=True)
