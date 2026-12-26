# Can a $200 account average $2/day (1%/day)? Push the risk dial far past the default and see.
import sys, numpy as np, pandas as pd, warnings
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); sys.path.insert(0, sys.argv[2]); import rh, strategy
d = rh.load(min_dvol=20e6)
t22 = pd.Timestamp("2022-01-01", tz="UTC")
print("since 2022, $200 start, BTC skipped, 7 bps, real funding")
print("target vol, gross cap | avg $/day at $200 | days >= +$2 | yearly growth | worst drop | account after 2022-2026")
for tv, cap in [(0.8, 3), (1.2, 4), (1.6, 6), (2.4, 8), (3.2, 10)]:
    p = strategy.Params(target_vol=tv, max_gross=cap, max_scale=20.0)
    W, _, _ = strategy.target_weights(d["c"], d["qv"], p, exclude=["BTC"])
    n, _ = rh.simulate(W, d); n = n[n.index >= t22]
    eq = 200 * np.cumprod(1 + n.clip(lower=-1).to_numpy())
    dead = np.argmax(eq < 2) if (eq < 2).any() else None
    st = rh.stats(n)
    end = f"${eq[-1]:,.0f}" if dead is None else f"wiped out ({n.index[dead].date()})"
    print(f"{tv*100:5.0f}% x{cap:<3} | ${200*n.mean():5.2f}           | {np.mean(n >= .01)*100:3.0f}%        | {st['cagr']*100:6.0f}%       | {st['mdd']*100:5.0f}%    | {end}", flush=True)
