# Does the Forecast pay as a daily book (like the Echo trader), alone or added to Echo?
# usage: python3 -I book.py SP val|test
import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
SP, PHASE = sys.argv[1], sys.argv[2]
sys.path.insert(0, SP + "/echo/r"); import rh
d = rh.load(min_dvol=20e6); c, ret, elig = d["c"], d["ret"], d["elig"]
S = pd.read_pickle(SP + "/fbook/scores.pkl")[PHASE].reindex_like(c)
A, B = ("2023-01-01", "2023-12-31") if PHASE == "val" else ("2024-01-01", "2026-11-30")
def per(n):
    x = n[(n.index >= pd.Timestamp(A, tz="UTC")) & (n.index <= pd.Timestamp(B, tz="UTC"))]
    return x, rh.stats(x)
def fin(T, tv=0.8, cap=3.0, scap=6.0):
    W = rh.vol_target(T, d, tv, cap=scap); g = W.abs().sum(1)
    return W.mul((cap / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
# Echo, exactly as the app trades it
v = ret.rolling(30, min_periods=15).std()
St = sum(np.tanh(2.5 * c.pct_change(L) / (v * np.sqrt(L))) for L in (7, 14, 28, 56)) / 4
ivm = sum(rh.inv_vol(ret, L) for L in [10, 15, 20, 30]) / 4
Techo = rh.concentrate(rh.ema_ens(rh.normalize((St * ivm).where(elig, 0.0)), (3, 5, 8)), 8).fillna(0.0)
We = fin(Techo); ne, te = rh.simulate(We, d); xe, se = per(ne)
def line(lab, n, t):
    x, s = per(n); tt = t.reindex(x.index)
    cor = np.corrcoef(x, xe)[0, 1]
    print(f"{lab:<34} CAGR {s['cagr']*100:6.0f}%  Sharpe {s['sh']:5.2f}  worst {s['mdd']*100:4.0f}%  turn/day {tt.mean():.2f}  corr w/ Echo {cor:+.2f}", flush=True)
    return s
print(f"== {PHASE}: {A} .. {B}")
line("Echo (as in the app)", ne, te)
ok = S.notna() & elig
books = {}
for sm in ((), (3, 5, 8)):
    for N in (8, 16, 0):
        T = rh.normalize((S * ivm).where(ok, 0.0))
        T = rh.concentrate(rh.ema_ens(T, sm), N).fillna(0.0)
        W = fin(T); n, t = rh.simulate(W, d); lab = f"Forecast top {N or 'all'}{' smoothed' if sm else ''}"
        line(lab, n, t); books[lab] = (T, W)
        for a in (0.5, 0.25):
            Wb = fin(a * W + (1 - a) * We); nb, tb = rh.simulate(Wb, d)
            line(f"  {int(a*100)}% of it + {int((1-a)*100)}% Echo", nb, tb)
# Forecast as a tilt inside Echo: keep Echo's names, but drop/shrink ones the Forecast disagrees with
for lab, (T, W) in list(books.items())[:0]: pass
Sz = S.where(ok)
agree = np.sign(Sz).reindex_like(Techo).fillna(0.0)
for k in (0.5, 1.0):
    Tt = Techo * (1 + k * agree * np.sign(Techo))
    Tt = Tt.clip(lower=0) .where(Techo > 0, Tt.clip(upper=0)) if False else Tt
    Tt = Tt.where(np.sign(Tt) == np.sign(Techo), 0.0)
    Wt = fin(rh.normalize(Tt)); nt, tt = rh.simulate(Wt, d)
    line(f"Echo tilted by Forecast sign x{k}", nt, tt)
