# Funding carry: hold the coin, short its perpetual by the same amount (price moves cancel), collect
# funding. A fixed rule, nothing fitted: weekly, the 5 liquid coins with the highest 7-day funding,
# only while that funding is positive; 4 legs of cost on every change (spot + perp, in and out).
import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
SP = sys.argv[1]
sys.path.insert(0, SP + "/echo/r"); import rh
d = rh.load(min_dvol=20e6); F, elig = d["F"].reindex_like(d["c"]).fillna(0.0), d["elig"]
f7 = F.rolling(7, min_periods=7).mean()
def run(N=5, every=7, cost_bps=10.0, minf=0.0):
    W = pd.DataFrame(0.0, index=F.index, columns=F.columns); last = None
    for i, t in enumerate(F.index):
        if i % every == 0 or last is None:
            s = f7.loc[t].where(elig.loc[t]).dropna(); s = s[s > minf].nlargest(N)
            last = pd.Series(1.0 / N, index=s.index) if len(s) else pd.Series(dtype=float)
        W.loc[t] = 0.0
        if len(last): W.loc[t, last.index] = last.values
    Wp = W.shift(1).fillna(0.0)
    earn = (Wp * F).sum(1)                       # the short perp receives funding when it is positive
    turn = (W - W.shift(1).fillna(0.0)).abs().sum(1)
    cost = 2 * turn.shift(1).fillna(0.0) * cost_bps / 1e4   # spot leg + perp leg
    return earn - cost, earn, cost
for N, cb in ((5, 10.0), (5, 20.0), (10, 10.0), (3, 10.0)):
    n, e, c_ = run(N, 7, cb)
    out = []
    for y in range(2020, 2027):
        m = n.index.year == y; out.append(f"{y}:{n[m].sum()*100:+.1f}%")
    m24 = n.index >= pd.Timestamp("2024-01-01", tz="UTC")
    print(f"top {N:>2}, {cb:.0f} bps a leg: " + " ".join(out) + f" | 2024-26 avg {n[m24].mean()*365*100:.1f}%/yr"
          f" (funding {e[m24].mean()*365*100:.1f}%, costs {c_[m24].mean()*365*100:.1f}%) · worst week {n.rolling(7).sum().min()*100:+.2f}%"
          f" · on $200 hedged: ${200*n[m24].mean():.3f}/day", flush=True)
