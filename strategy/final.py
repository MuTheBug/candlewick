"""Ensembles of top train configs. usage: final.py freeze | valid | holdout
freeze: pick configs from train search logs -> configs.json   valid: 2024 only (2025+ never loaded)   holdout: 2025-01..2026-11"""
import sys, json, glob
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
import search as Q
from engine import *; from signals import *

TREND = dict(n_trend=30, lbs=(10, 20, 40, 80), short=0.5)
HAND = dict(n=60, q=0.4, smooth=5, min_age=30, w_carry=1, k_carry=3, w_taker=1, k_taker=10, w_mom=.5, L_mom=14, w_hi=.5, k_hi=60, w_lowvol=.5, k_lowvol=20, neutral="dollar", a_trend=.5, band=.2, **TREND)
ZERO = {k: 0 for k in ("w_carry", "w_taker", "w_mom", "w_hi", "w_lowvol")}

def _one(a):
    end, c = a
    if Q.P is None: Q.init(end)
    return Q.build(c, 0.2)
def ensemble(end, cfgs, P, ex, vt=0.2, max_gross=3.0, max_w=0.25, max_short=None):
    Ws = [w for w in ex.map(_one, [(end, c) for c in cfgs]) if w is not None]; W = sum(Ws) / len(Ws)
    return vol_target(P, W, simulate(P, W)["net"], vt, max_gross=max_gross, max_w=max_w, max_short=max_short)

FROZEN = dict(k=50, vt=0.40, max_gross=3.0, max_w=0.25, max_short=0.05, band=0.2)   # fixed before the holdout run

def freeze(k=20):
    R = [json.loads(l) for f in sorted(glob.glob(f"{D}/search_*.jsonl")) for l in open(f)]
    for r in R: r["cfg"]["lbs"] = tuple(r["cfg"]["lbs"])
    R.sort(key=lambda r: -r["score"]); top = [r["cfg"] for r in R[:k]]
    C = dict(frozen=[r["cfg"] for r in R[:FROZEN["k"]]], top20=top, xs_only=[{**c, "a_trend": 0} for c in top], hand=[HAND], trend_only=[{**HAND, **ZERO, "a_trend": 1}], n_trials=len(R))
    json.dump(C, open("configs.json", "w"), indent=0, default=float); print("froze", {k: len(v) for k, v in C.items() if isinstance(v, list)}, "from", len(R), "trials")
def cfgs():
    C = json.load(open("configs.json"))
    for v in C.values():
        if isinstance(v, list):
            for c in v: c["lbs"] = tuple(c["lbs"])
    return C
def row(P, W, split, band=0.2, cost=1.0):
    m = mask(P, split); s = simulate(P, W, cost, band); x = s["net"][m]; st = stats(x); mt = pd.Series(x, P["dates"][m]).add(1).resample("QE").prod().sub(1)
    cb = np.corrcoef(x, P["r"][m][:, P["btc"]])[0, 1]
    return {k: round(float(v), 2) for k, v in dict(**st, price=s["price"][m].mean() * 365, fund=s["fund"][m].mean() * 365, cost=s["cost"][m].mean() * 365, turn=s["turn"][m].mean(), gross=s["gross"][m].mean(), net_exp=s["nete"][m].mean(), corr_btc=cb).items()}, [round(v, 2) for v in mt]

def frozen_weights(end, P, ex):
    f = FROZEN; return ensemble(end, cfgs()["frozen"], P, ex, f["vt"], f["max_gross"], f["max_w"], f["max_short"])
def hourly_dd(P, H, net, split):
    """equity marked every hour with the day's positions held; returns max drawdown and worst intraday excursion"""
    m = np.where(mask(P, split))[0]; eq = peak = 1.0; dd = worst = 0.0
    for t in m:
        i = np.where(H[t] != 0)[0]; p = P["path"][t][i] / P["exec"][t][i, None]
        p = pd.DataFrame(np.c_[np.ones(len(i)), p]).ffill(axis=1).values[:, 1:]; x = 1 + (H[t][i, None] * (p - 1)).sum(0)
        lo = eq * x.min() if len(i) else eq; peak = max(peak, eq * x[:-1].max() if len(i) else eq); worst = min(worst, x.min() - 1 if len(i) else 0); dd = min(dd, lo / peak - 1)
        eq *= 1 + net[t]; peak = max(peak, eq)
    return dd, worst

if __name__ == "__main__":
    mode = sys.argv[1]
    if mode == "freeze": freeze(); sys.exit()
    end = {"valid": SPLITS["valid"][1], "holdout": None}[mode]; P = prep(load(end=end, path=True))
    with ProcessPoolExecutor(4, initializer=Q.init, initargs=(end,)) as ex:
        names = sys.argv[2:] or ["frozen"]; sp = ("train", "valid") if mode == "valid" else ("holdout",)
        for nm in names:
            W = frozen_weights(end, P, ex) if nm == "frozen" else ensemble(end, cfgs()[nm], P, ex)
            s = simulate(P, W, band=FROZEN["band"])
            if nm == "frozen": np.savez_compressed(f"{D}/frozen_{mode}.npz", net=s["net"], price=s["price"], fund=s["fund"], cost=s["cost"], H=s["W"], dates=P["dates"].values, syms=P["syms"], btc=P["r"][:, P["btc"]])
            for x in sp:
                r, q = row(P, W, x); print(f"{nm} {x}", r, "\n   quarters", q)
                print("   2x costs", {k: v for k, v in row(P, W, x, cost=2)[0].items() if k in ("sharpe", "cagr", "mdd")}, " hourly max DD, worst intraday: %.1f%% %.1f%%" % tuple(100 * v for v in hourly_dd(P, s["W"], s["net"], x)))
