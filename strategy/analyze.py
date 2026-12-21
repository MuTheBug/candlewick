"""Which knobs matter across all train trials (marginal mean of score), plus the consensus of the top trials."""
import glob, json, sys
import numpy as np, pandas as pd
from engine import D
R = [json.loads(l) for f in sorted(glob.glob(f"{D}/search_*.jsonl")) for l in open(f)]
X = pd.DataFrame([{**r["cfg"], "lbs": str(r["cfg"]["lbs"]), "score": r["score"], "sharpe": r["sharpe"], "y22": r["yrs"][2], "y23": r["yrs"][3], "mdd": r["mdd"]} for r in R])
print(len(X), "trials; sharpe quantiles", X.sharpe.quantile([.05, .25, .5, .75, .95, 1]).round(2).tolist())
top = X.nlargest(max(20, len(X) // 25), "score"); knobs = [c for c in X if c not in ("score", "sharpe", "y22", "y23", "mdd")]
for k in knobs:
    g = X.groupby(k)[["score", "y22", "y23"]].mean().round(2); s = top[k].value_counts(normalize=True).round(2)
    print(f"{k:9s}", "  ".join(f"{i}: {v.score:.2f} [{v.y22:.1f},{v.y23:.1f}] top{int(100*s.get(i,0))}%" for i, v in g.iterrows()))
