import sys, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); import rh
exec(open(sys.argv[1] + "/e2.py").read().split("speeds = ")[0].split("import rh\n")[1])
def row(nm, W, cost=7):
    net, turn = rh.simulate(lev(W), d, cost_bps=cost)
    n15, _ = rh.simulate(lev(W), d, cost_bps=15)
    print(f"{nm:<34} {sh(net,'2020-04-03','2021-12-31'):5.2f} | {sh(net,'2022-01-01','2024-12-31'):4.2f} | 15bp {sh(n15,'2022-01-01','2024-12-31'):4.2f} | turn {turn[turn.index<pd.Timestamp('2025-01-01',tz='UTC')].mean():.2f}", flush=True)
print("variant                            20-21 | 22-24 | 22-24@15bp | turnover")
for top in [5, 8]:
    row(f"7-56 top{top}", book((7,14,28,56), top))
    row(f"7-56 top{top} k=3", book((7,14,28,56), top, k=3.0))
    row(f"7-56 top{top} spans()", book((7,14,28,56), top, spans=()))
    row(f"7-56 top{top} spans(5,10,15)", book((7,14,28,56), top, spans=(5,10,15)))
    row(f"multi 5..90 top{top}", book((5,7,10,14,20,28,40,56,90), top))
    row(f"7-56 top{top} ivl30", book((7,14,28,56), top, ivl=30))
