# eleventh search, step 1: how patient must hourly trading be? kappa and smoothing of the forecasts. usage: w5.py NAME+NAME
import sys, numpy as np, pandas as pd, engine2 as E2, rounds.w3 as W3
from rounds.w2 import table, A, B
G = W3.setup(); Z = table(); p = np.mean([np.load(f"{E2.D}/w2_{q}.npy") for q in sys.argv[1].split("+")], 0); x = E2.onto(G, Z, p * Z["vol"] * 24 ** .5)
def smooth(x, h): return x if not h else np.where(np.isfinite(x), pd.DataFrame(x).ewm(halflife=h, min_periods=1, ignore_na=False).mean().values, np.nan)
for h in map(float, sys.argv[2].split(",")):
    mu, U, v = E2.neutral(G, smooth(x, h))
    for st in map(int, sys.argv[3].split(",")):
        for kap in map(float, sys.argv[4].split(",")): W3.show(f"{sys.argv[1][:18]} half {h:g}h every {st}h x{kap:g}", W3.trade(mu, v, U, st, kap), st, False)
