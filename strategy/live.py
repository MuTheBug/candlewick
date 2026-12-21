"""The strategy exactly as the phone app computes it: only daily aggregates of 4h candles, and sleeve volatility from
close-to-close moves (no fills, fees or funding in the *sizing*). Reference for the C++ port and for its backtest.
usage: live.py compare   (against the research version; P&L still uses real fills, fees, slippage and funding)"""
import json, os, sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
import engine as E, signals as S, final as F
HERE = os.path.dirname(os.path.abspath(__file__))

def live_panel(P, rv4):
    """panel for the signal code built from what the app has: close, volume, taker volume, rv4, funding, age"""
    L = {k: P[k] for k in ("close", "qv", "tbqv", "fsig", "adv", "age", "crypto", "syms", "dates")}
    L["rv"] = rv4; L["tradable"] = np.isfinite(P["close"])
    nx = np.full_like(P["close"], np.nan); nx[:-1] = P["close"][1:]
    L["r"] = np.nan_to_num(nx / P["close"] - 1)
    return S.prep(L)

def net(L, W): return (np.where(L["tradable"], np.nan_to_num(W), 0.0) * L["r"]).sum(1)
def build(L, c):
    U = S.universe(L, c["n"], c["min_age"]); Z, W = None, 0
    for f, a in (("carry", "k"), ("taker", "k"), ("mom", "L"), ("hi", "k"), ("lowvol", "k")):
        if c["w_" + f]: x = c["w_" + f] * S.zrank(S.FACTORS[f](L, **{a: c[f"{a}_{f}"]}), U).fillna(0).where(U); Z = x if Z is None else Z + x
    if Z is not None: X = S.xs(L, U, Z, c["q"], c["smooth"], c["neutral"]); W = W + S.vol_target(L, X, net(L, X), 0.2, max_gross=10, max_w=1)
    if c["a_trend"]:
        u = S.universe(L, c["n_trend"], 60); X = S.trend(L, u, c["lbs"], c["short"]); W = W + c["a_trend"] * S.vol_target(L, X, net(L, X), 0.2, max_gross=10, max_w=1)
    return S.vol_target(L, W, net(L, W), 0.2, max_gross=3)

_L = None
def _init(rv, zero): 
    global _L; _L = live_panel(E.load(), rv); _L["zero"] = zero
def _job(c): return build(_L, {**c, **{k: 0 for k in _L["zero"]}})
def weights(zero=(), workers=4):
    rv = np.load(f"{E.D}/rv4.npz")["rv4"]
    with ProcessPoolExecutor(workers, initializer=_init, initargs=(rv, zero)) as ex: Ws = list(ex.map(_job, F.cfgs()["frozen"], chunksize=4))
    return sum(Ws) / len(Ws)
def finish(L, W0, vt=F.FROZEN["vt"]):
    f = F.FROZEN; return S.vol_target(L, W0, net(L, W0), vt, max_gross=f["max_gross"], max_w=f["max_w"], max_short=f["max_short"])

if __name__ == "__main__":
    P = S.prep(E.load()); L = live_panel(P, np.load(f"{E.D}/rv4.npz")["rv4"])
    def show(tag, W, **k):
        s = E.simulate(P, W, band=.2, **k); o = []
        for sp in E.SPLITS: st = E.stats(s["net"][E.mask(P, sp)]); o.append(f"{sp} SR {st['sharpe']:.2f} CAGR {st['cagr']:.0%} DD {st['mdd']:.0%}")
        print(f"{tag:26s}", " | ".join(o), flush=True); return s
    W0 = weights(workers=2 if len(sys.argv) > 2 else 4); np.savez_compressed(f"{E.D}/live_w0.npz", W0=W0); W = finish(L, W0); show("phone version", W)
    z = np.load(f"{E.D}/frozen_holdout.npz")["H"]; m = E.mask(P, "holdout"); a, b = W[m], z[m]
    print("weights vs research, holdout: correlation", round(np.corrcoef(a[(a != 0) | (b != 0)], b[(a != 0) | (b != 0)])[0, 1], 3))
    show("no taker data", finish(L, weights(("w_taker",), 2 if len(sys.argv) > 2 else 4)))
    rng = np.random.default_rng(0)
    for i in range(3): show(f"15% of coins not on Bybit #{i+1}", np.where(rng.random(W.shape[1]) < .15, 0, W))
