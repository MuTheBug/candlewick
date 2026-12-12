import sys, numpy as np, pandas as pd, warnings
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); sys.path.insert(0, sys.argv[2]); import rh, strategy
d = rh.load(min_dvol=20e6)
Wr = pd.read_pickle(sys.argv[1] + "/../v2_W.pkl")
for fund in [True, False]:
    W, el, sc = strategy.target_weights(d["c"], d["qv"], funding=d["F"] if fund else None)
    print("funding in vol est" if fund else "no funding in vol est", "max |diff|", float((W - Wr).abs().max().max()), "elig equal", bool((el == d["elig"]).all().all()))
    n, _ = rh.simulate(W, d); rh.report(n, "strategy.py", show_oos=True)
