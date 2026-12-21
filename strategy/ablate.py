"""After-the-fact holdout ablation: does the result depend on the alt-short cap or on one month? Reporting only, nothing is re-tuned."""
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
import search as Q, final as F
from engine import *; from signals import *
if __name__ == "__main__":
    P = prep(load()); m = mask(P, "holdout"); f = F.FROZEN; pr = lambda t, x: print(f"{t:24s}", {k: round(float(v), 2) for k, v in stats(x).items()})
    with ProcessPoolExecutor(4, initializer=Q.init, initargs=(None,)) as ex: Ws = list(ex.map(F._one, [(None, c) for c in F.cfgs()["frozen"]])); 
    W0 = sum(Ws) / len(Ws); n0 = simulate(P, W0)["net"]
    for ms in (f["max_short"], None): pr(f"alt-short cap {ms}", simulate(P, vol_target(P, W0, n0, f["vt"], max_gross=3, max_w=.25, max_short=ms), band=.2)["net"][m])
    x = pd.Series(np.load(f"{D}/frozen_holdout.npz")["net"][m], P["dates"][m]); mo = x.index.strftime("%Y-%m"); best = (1 + x).groupby(mo).prod().idxmax()
    pr(f"without {best}", x[mo != best]); eq = (1 + x).cumprod(); print("drawdown at the end of data", round(eq.iloc[-1] / eq.cummax().iloc[-1] - 1, 3), "$1 ->", round(eq.iloc[-1], 2))
    print("single configs, holdout sharpe 10/50/90%", np.quantile([stats(simulate(P, w, band=.2)["net"][m])["sharpe"] for w in Ws], [.1, .5, .9]).round(2))
