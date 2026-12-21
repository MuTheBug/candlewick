# The one look at 2024-2026. Frozen on 2023: Forecast top 16 (not smoothed), 50/50 with Echo,
# re-targeted to 80% yearly volatility, gross capped at 3x. Weights fit 2020-2023 only.
import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
SP = sys.argv[1]
sys.path.insert(0, SP + "/echo/r"); import rh
d = rh.load(min_dvol=20e6); c, ret, elig = d["c"], d["ret"], d["elig"]
S = pd.read_pickle(SP + "/fbook/scores.pkl")["test"].reindex_like(c)
A, B = pd.Timestamp("2024-01-01", tz="UTC"), pd.Timestamp("2026-11-30", tz="UTC")
def fin(T, tv=0.8, cap=3.0, scap=6.0):
    W = rh.vol_target(T, d, tv, cap=scap); g = W.abs().sum(1)
    return W.mul((cap / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
v = ret.rolling(30, min_periods=15).std()
St = sum(np.tanh(2.5 * c.pct_change(L) / (v * np.sqrt(L))) for L in (7, 14, 28, 56)) / 4
ivm = sum(rh.inv_vol(ret, L) for L in [10, 15, 20, 30]) / 4
We = fin(rh.concentrate(rh.ema_ens(rh.normalize((St * ivm).where(elig, 0.0)), (3, 5, 8)), 8).fillna(0.0))
ok = S.notna() & elig
def fbook(N): return fin(rh.concentrate(rh.normalize((S * ivm).where(ok, 0.0)), N).fillna(0.0))
Wf = {N: fbook(N) for N in (16, 8, 0)}
W = {"Echo alone (as in the app)": We,
     "FROZEN: Forecast 16 + Echo 50/50": fin(0.5 * Wf[16] + 0.5 * We),
     "Forecast 16 alone": Wf[16],
     "(alt) Forecast 8 + Echo 50/50": fin(0.5 * Wf[8] + 0.5 * We),
     "(alt) Forecast all + Echo 50/50": fin(0.5 * Wf[0] + 0.5 * We)}
ne = rh.simulate(We, d)[0]; xe = ne[(ne.index >= A) & (ne.index <= B)]
def yrs(x):
    eq = (1 + x).cumprod(); y = eq.resample("YE").last(); r = y.pct_change(); r.iloc[0] = y.iloc[0] - 1
    return " ".join(f"{t.year}:{q*100:+.0f}%" for t, q in r.items())
def usd(x):
    lr = np.log1p(x.to_numpy()); cs = np.concatenate([[0], np.cumsum(lr)])
    g = lambda n: np.exp(cs[n:] - cs[:-n]) - 1
    d1, m1, y1 = g(1), g(30), g(365)
    return (f"$200: avg ${200*x.mean():.2f}/day · days >=+$2 {np.mean(d1>=.01)*100:.0f}% · days <=-$2 {np.mean(d1<=-.01)*100:.0f}% · "
            f"worst day ${200*d1.min():.0f} · worst month ${200*m1.min():.0f} · months >=+$2 {np.mean(m1>=.01)*100:.0f}% · "
            f"year-end median ${np.median(200*(1+y1)):.0f}, worst ${200*(1+y1.min()):.0f}")
print("== 2024-01-01 .. 2026-11-30 (held out; 7 bps a side, real funding)")
for lab, w in W.items():
    for cost in ((4, 7, 15) if lab.startswith(("Echo", "FROZEN")) else (7,)):
        n, t = rh.simulate(w, d, cost_bps=cost); x = n[(n.index >= A) & (n.index <= B)]; s = rh.stats(x)
        print(f"{lab:<36} {cost:>2} bps  CAGR {s['cagr']*100:5.0f}%  Sharpe {s['sh']:5.2f}  worst {s['mdd']*100:4.0f}%  corr Echo {np.corrcoef(x, xe)[0,1]:+.2f}  turn/day {t.reindex(x.index).mean():.2f}", flush=True)
        if cost == 7:
            print(" " * 38 + yrs(x)); print(" " * 38 + usd(x))
# where does the forecast book make its money
Wp = Wf[16].shift(1).fillna(0.0); R = ret.reindex_like(Wp).fillna(0.0); m = (Wp.index >= A) & (Wp.index <= B)
for side, msk in (("longs", Wp > 0), ("shorts", Wp < 0)):
    print(f"Forecast 16 gross from {side}: {(Wp.where(msk, 0) * R).sum(1)[m].sum()*100:.0f}% (sum of daily)")
print("avg net long fraction of the Forecast book:", round(float((Wp.sum(1) / Wp.abs().sum(1).replace(0, np.nan))[m].mean()), 2))
pd.to_pickle(W, SP + "/fbook/test_W.pkl")
