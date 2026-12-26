import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); sys.path.insert(0, sys.argv[1] + "/../lib"); import rh, echo, rift
exec(open(sys.argv[1] + "/e2.py").read().split("speeds = ")[0].split("import rh\n")[1])
F = d["F"]
T = book((7,14,28,56), 8, k=2.5)
B = echo.residual_continuation(c, ret, elig, beta_window=60, formations=(3,5,8), cap=0.10)
ls = rh.load_ls(list(c.columns), c.index)
C = echo.positioning_sleeve(c, ret, elig, ls, fade=True, lag=1, beta_window=60, cap=0.10)
R = rift.rift_weights(c, ret, elig).ffill().fillna(0.0)
f7 = F.rolling(21, min_periods=7).mean().where(elig)   # daily funding avg (3 settlements summed per day)
z = f7.sub(f7.mean(1), axis=0).div(f7.std(1), axis=0)
K = rh.normalize((-np.tanh(z) * rh.inv_vol(ret, 30)).where(elig, 0.0)).fillna(0.0)
K = rh.ema_ens(K, (3, 5, 8))
sl = dict(T=T, B=B, C=C, RIFT=R, CARRY=K)
vt = {k: rh.vol_target(v.fillna(0.0), d, 0.40) for k, v in sl.items()}
nets = {}
for k, v in vt.items():
    n, _ = rh.simulate(v, d); nets[k] = n
    print(f"{k:<6} 20-21 {sh(n,'2020-04-03','2021-12-31'):5.2f}  22-24 {sh(n,'2022-01-01','2024-12-31'):5.2f}", flush=True)
N = pd.DataFrame(nets); N = N[(N.index >= pd.Timestamp("2022-01-01", tz="UTC")) & (N.index <= rh.IS_END)]
print("corr 2022-24\n", N.corr().round(2))
def blend(ws):
    W = sum(w * vt[k] for k, w in ws.items())
    n, t = rh.simulate(lev(W, 0.40, 2.0), d)
    return n
for ws in [dict(T=1), dict(T=.8,B=.2), dict(T=.7,C=.3), dict(T=.6,B=.2,C=.2), dict(T=.8,CARRY=.2), dict(T=.6,C=.2,CARRY=.2),
           dict(T=.5,B=.2,C=.2,CARRY=.1), dict(T=.8,RIFT=.2)]:
    n = blend(ws)
    print(f"{str(ws):<45} 20-21 {sh(n,'2020-04-03','2021-12-31'):5.2f}  22-24 {sh(n,'2022-01-01','2024-12-31'):5.2f}  2023-24 {sh(n,'2023-01-01','2024-12-31'):5.2f}", flush=True)
