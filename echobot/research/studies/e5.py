import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); sys.path.insert(0, sys.argv[1] + "/../lib"); import rh, echo
exec(open(sys.argv[1] + "/e2.py").read().split("speeds = ")[0].split("import rh\n")[1])
T = book((7,14,28,56), 8, k=2.5).fillna(0.0)
ls = rh.load_ls(list(c.columns), c.index)
C = echo.positioning_sleeve(c, ret, elig, ls, fade=True, lag=1, beta_window=60, cap=0.10).fillna(0.0)
def mk(useC, lb=30, tv=0.40, x=2.0, cap=3.0):
    W = rh.vol_target(T, d, 0.40, lb)
    if useC: W = 0.7 * W + 0.3 * rh.vol_target(C, d, 0.40, lb)
    W = rh.vol_target(W, d, tv, lb) * x
    g = W.abs().sum(1); return W.mul((cap / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
def hold(W, every):
    if every == 1: return W
    days = np.arange(len(W)); out = 0
    for ph in range(every):
        m = pd.Series((days % every) == ph, index=W.index)
        out = out + W.where(m, np.nan).ffill().fillna(0.0)
    return out / every
def pr(nm, W):
    n, t = rh.simulate(W, d)
    s = rh.stats(n[(n.index >= pd.Timestamp('2020-04-03', tz='UTC')) & (n.index <= rh.IS_END)])
    print(f"{nm:<30} 20-21 {sh(n,'2020-04-03','2021-12-31'):5.2f} 22-24 {sh(n,'2022-01-01','2024-12-31'):5.2f} 23-24 {sh(n,'2023-01-01','2024-12-31'):5.2f} | IS cagr {s['cagr']*100:5.0f}% mdd {s['mdd']*100:4.0f}% turn {t.mean():.2f}", flush=True)
for useC in [False, True]:
    tag = "T+C" if useC else "T"
    base = mk(useC)
    pr(f"{tag} daily", base)
    for e in [2, 3]: pr(f"{tag} every{e} tranched", hold(base, e))
    for lb in [15, 60]: pr(f"{tag} vol lb {lb}", mk(useC, lb=lb))
    for cap in [2.0, 4.0]: pr(f"{tag} gross cap {cap}", mk(useC, cap=cap))
    btc = c["BTC"]; up = (btc > btc.rolling(100).mean()).shift(0)
    W = base.copy(); W[base > 0] = base[base > 0].mul(np.where(up, 1.0, 0.5), axis=0)
    pr(f"{tag} halve longs in BTC downtrend", W)
