"""Finalists on the 8h clock. usage: final8.py train | valid | holdout NAME.   train/valid never load 2025+; train never loads 2024+."""
import json, sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
import engine as E, signals as S, ml, search8 as Q
OLD = json.load(open("bybit_configs.json"))["frozen"]; NEW = json.load(open("configs8.json"))["frozen"]
def fac(f, p):   # the first version's signals with every window counted in days, on any clock
    G = Q.G; k = G["k"]; lc = G["lc"]; r = lc.diff(); ro = lambda x, d: x.rolling(d * k, min_periods=max(1, d * k // 2)); fd = pd.DataFrame(G["fund"]).where(G["live"]) * 1.; per = lambda d, mp: fd.rolling(d * k, min_periods=max(1, mp * k)).mean()
    if f == "mom": return lc.diff(p * k) / (G["vol"] * p ** .5)
    if f == "resmom": x = r - G["beta"].shift(1).mul(r[G["btc"]], axis=0); return ro(x, p).sum() / (ro(x, p).std() * (p * k) ** .5)
    if f == "carry": return -per(p, p // 2)
    if f == "dcarry": return -(per(p, 0) - per(30, 10))
    if f == "hi": return lc - ro(lc, p).max()
    if f == "lowvol": return -np.sqrt(pd.DataFrame(G["rv2"]).where(G["live"]).rolling(k).sum()).rolling(p * k, min_periods=p * k // 2).mean()
    if f == "clv": h, l, c = pd.DataFrame(G["h"]).rolling(k).max(), pd.DataFrame(G["l"]).rolling(k).min(), np.exp(lc); return ro((2 * c - h - l) / (h - l).where(h > l), p).mean()
    if f == "smooth_": return lc.diff(p * k) / ro(lc.diff(k).abs(), p).mean() / p
def old_build(c):
    G = Q.G; U = Q.memo(("U", c["n"], c["min_age"]), lambda: ml.universe(G, c["n"], c["min_age"])); Z = None; W = 0
    for f in ("carry", "dcarry", "mom", "resmom", "hi", "lowvol", "clv", "smooth_"):
        if c["w_" + f]: x = c["w_" + f] * Q.memo(("o", f, c["p_" + f], c["n"], c["min_age"]), lambda: np.nan_to_num(S.zrank(fac(f, c["p_" + f]).values, U).values).astype(np.float32)); Z = x if Z is None else Z + x
    if Z is not None: W = W + ml.vt(G, ml.book(G, U, Z, c["q"], c["smooth"], c["neutral"]), max_gross=10, max_w=1)
    if c["a_trend"]: W = W + c["a_trend"] * Q.memo(("tr", c["n_trend"], tuple(c["lbs"]), c["short"]), lambda: ml.vt(G, ml.trend(G, ml.universe(G, c["n_trend"], 60), c["lbs"], c["short"]), max_gross=10, max_w=1))
    return ml.vt(G, W)
def job(a):
    end, step, which, part = a; Q.init(end, step); cs = (OLD if which == "old" else NEW)[part::2]; b = old_build if which == "old" else Q.build; return sum(b(c) for c in cs) / 50
def books(end, ex, need=("old24", "old8", "new8")):
    J = [(end, int(n[3:]), n[:3], p) for n in need for p in (0, 1)]; R = list(ex.map(job, J)); return {n: R[2 * i] + R[2 * i + 1] for i, n in enumerate(need)}
def show(tag, W0, spans, vt=.4, mult=1., **k):
    G = Q.G; k = {"max_short": .05, **k}; s = Q.sim(G, ml.vt(G, W0, vt, **k), mult=mult); print(f"{tag:24s} " + " | ".join(ml.line(G, s, *E.SPLITS[q]) for q in spans), flush=True); return s
if __name__ == "__main__":
    mode = sys.argv[1]; end = {"train": "2024-01-01", "valid": "2025-01-01", "holdout": "2026-11-30"}[mode]; sp = {"train": ("train",), "valid": ("train", "valid"), "holdout": ("holdout",)}[mode]
    with ProcessPoolExecutor(4) as ex: B = books(end, ex)
    np.savez_compressed(f"{E.D}/books_{mode}.npz", **{k: v.astype(np.float32) for k, v in B.items()})
    Q.init(end, 24); show("frozen, daily", B["old24"], sp); Q.init(end, 8); B["both8"] = (B["old8"] + B["new8"]) / 2
    for n in (("old8", "new8", "both8") if mode != "holdout" else sys.argv[2:3]):
        for v in (.4, .6): show(f"{n} vol {v}", B[n], sp, v)
        show(f"{n} 2x costs", B[n], sp, mult=2.)
