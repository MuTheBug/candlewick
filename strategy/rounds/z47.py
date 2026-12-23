# fifteenth search: do strong forecasts deserve more or less than their size? Forecasts raised to a power, the same overall size. 2021-07..2024-12, both fill rules. usage: UNI=all z47.py
import time
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z36 as Y, rounds.z46 as V
def bent(p, g): o = np.nan_to_num(p); q = np.sign(o) * np.abs(o) ** (1 + g); s = pd.Series(np.nanstd(np.where(np.isfinite(p), p, np.nan), 1)).ewm(halflife=720, min_periods=24).mean().bfill().values; u = pd.Series(np.nanstd(np.where(np.isfinite(p), q, np.nan), 1)).ewm(halflife=720, min_periods=24).mean().bfill().values; return np.where(np.isfinite(p), q * (s / np.maximum(u, 1e-12))[:, None], np.nan)
def middle(p, a): return p - a * np.nanmean(p, 1)[:, None]      # a part of the hour's mean forecast taken out
if __name__ == "__main__":
    t = time.time(); A = dict(a=1., share=.2); V.start(V.B); V.go([("as it is", lambda k, X: Y.trade(X, Y.F[k][V.B], **A))] + [(f"forecast ^{1 + g:g}", lambda k, X, g=g: Y.trade(X, bent(Y.F[k][V.B], g), **A)) for g in (-.3, -.15, .15, .3, .6)] + [(f"less {a:.0%} of the hour's mean", lambda k, X, a=a: Y.trade(X, middle(Y.F[k][V.B], a), **A)) for a in (.5, 1.)]); print(round(time.time() - t), "s")
