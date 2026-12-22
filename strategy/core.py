"""The app's 50 settings with one part of the machinery changed (PROTOCOL9.md): correlation-aware rankings, or the ranking and trend halves on their own.
usage: core.py END NAME [shrink halflife]   -> <DATA>/core_<END>_<NAME>.npz   (NAME: aware..., rank, trend)"""
import sys, numpy as np, pandas as pd, old as O, engine as E, signals as S, sleeves as Sl, split as Sp, bybit_search as B
from concurrent.futures import ProcessPoolExecutor
V = O.V
def build(c, change=None, part=None):      # bybit_search.build with `change` applied to the ranking's positions
    L = B.L; U = B.memo(("U", c["n"], c["min_age"]), lambda: S.universe(L, c["n"], c["min_age"])); Z, W = None, np.zeros(L["close"].shape)
    for f, (a, _) in B.FACT.items():
        if c["w_" + f] and part != "trend": x = c["w_" + f] * B.memo((f, c["p_" + f], c["n"], c["min_age"]), lambda: S.zrank(S.FACTORS[f](L, **{a: c["p_" + f]}), U).fillna(0).where(U)); Z = x if Z is None else Z + x
    if Z is not None:
        X = S.xs(L, U, Z, c["q"], c["smooth"], c["neutral"]); X = X if change is None else change(X); W = W + S.vol_target(L, X, V.net(L, X), .2, max_gross=10, max_w=1)
    if c["a_trend"] and part != "rank":
        def tr(): u = S.universe(L, c["n_trend"], 60); X = S.trend(L, u, tuple(c["lbs"]), c["short"]); return S.vol_target(L, X, V.net(L, X), .2, max_gross=10, max_w=1)
        W = W + c["a_trend"] * B.memo(("tr", c["n_trend"], tuple(c["lbs"]), c["short"]), tr)
    return S.vol_target(L, W, V.net(L, W), .2, max_gross=3)
def job(a):
    end, name, sh, hl, p, n = a
    if B.L is None: Sl.start(end)
    ov = O.NOFUND if O.OLD else {}; ch = (lambda X: Sp.aware(X, sh, hl)) if name.startswith("aware") else None; return sum(build({**c, **ov}, ch, name if name in ("rank", "trend") else None) for c in O.CFG[p::n])
if __name__ == "__main__":
    end, name = sys.argv[1:3]; sh, hl = (float(sys.argv[3]), float(sys.argv[4])) if len(sys.argv) > 3 else (None, None); w = 1 if len(sys.argv) > 5 else 3
    with ProcessPoolExecutor(w) as ex: W = sum(ex.map(job, [(end, name, sh, hl, p, 6) for p in range(6)])) / len(O.CFG)
    np.savez_compressed(f"{E.D}/core_{end}_{name}.npz", W0=W); print(name, "done", W.shape)
