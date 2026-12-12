import sys, numpy as np, pandas as pd, warnings
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); sys.path.insert(0, sys.argv[2]); import rh, strategy
d = rh.load(min_dvol=20e6)
W, el, sc = strategy.target_weights(d["c"], d["qv"])
n, _ = rh.simulate(W, d)
Wp = W.shift(1)
worst = n.nsmallest(8)
for t, v in worst.items():
    print(f"{t.date()} {v*100:+.0f}%  gross {Wp.loc[t].abs().sum():.2f} net {Wp.loc[t].sum():+.2f} scale {sc.shift(1).loc[t]:.2f} elig {int(el.shift(1).loc[t].sum())}")
print("2020-03 detail:")
x = Wp.loc["2020-03-10":"2020-03-13"]
for t in x.index: print(t.date(), {k: round(v, 2) for k, v in x.loc[t][x.loc[t].abs() > 0].items()})
