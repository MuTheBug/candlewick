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
print("target vol, gross cap | IS CAGR, maxDD | 22-24 CAGR, maxDD | worst day intraday (all legs at worst h/l)")
for tv in [0.6, 0.8, 1.0, 1.2]:
    for cap in [2.0, 3.0, 4.0]:
        W = fin(tv, cap); n, _ = rh.simulate(W, d)
        Wp = W.shift(1).fillna(0.0)
        adverse = (Wp.clip(lower=0) * Lo.fillna(0)).sum(1) + (Wp.clip(upper=0) * H.fillna(0)).sum(1)
        a, b = rh.stats(sl(n, "2020-04-03")), rh.stats(sl(n, "2022-01-01"))
        print(f"{tv:4.1f} {cap:3.0f} | {a['cagr']*100:6.0f}% {a['mdd']*100:5.0f}% | {b['cagr']*100:5.0f}% {b['mdd']*100:5.0f}% | {sl(adverse,'2020-04-03').min()*100:5.0f}%  gross med {sl(W.abs().sum(1),'2020-04-03').median():.2f}", flush=True)
