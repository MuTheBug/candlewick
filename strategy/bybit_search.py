"""Re-tune with only what Bybit's public API offers: candles, turnover, funding (no taker-buy volume). TRAIN rows only.
Same method as search.py: random trials, score = mean - 0.5*std of yearly Sharpe, average of the top 50.
usage: bybit_search.py SEED N | freeze"""
import glob, json, sys, time
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
import engine as E, signals as S, live as V
from search import score
E.FEE = 5.5e-4                                                                  # Bybit taker fee
LIQ = 0.35   # assumed Bybit turnover as a share of Binance's: the $10M/day floor bites earlier and slippage is higher
def bybitify(P):
    P["adv"] = P["adv"] * LIQ; P["slip"] = np.clip(3e-4 * np.sqrt(1e8 / np.maximum(P["adv"], 1e4)), 1e-4, 50e-4); return P
FACT = dict(carry=("k", [1, 3, 7, 14, 30]), dcarry=("a", [1, 3, 7]), mom=("L", [7, 14, 30, 60]), resmom=("L", [7, 14, 30, 60]),
            hi=("k", [30, 60, 90]), lowvol=("k", [20, 60]), clv=("k", [5, 10, 20]), smooth_=("L", [7, 14, 30]))
S.FACTORS["smooth_"] = S.f_smooth
GRID = dict(n=[30, 40, 60, 80, 100], q=[0.0, 0.2, 0.4, 0.6], smooth=[3, 5, 10], min_age=[30, 60, 120], neutral=["beta", "dollar"],
            a_trend=[0, .25, .5, .75, 1], n_trend=[10, 20, 30, 60], lbs=[(10, 20, 40), (20, 40, 80), (10, 20, 40, 80)], short=[0, .5, 1])
L, P, C = None, None, {}
def init(end):
    global L, P
    raw = bybitify(E.load(end=end)); z = np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]; ix = {s: i for i, s in enumerate(z)}
    rv = np.load(f"{E.D}/rv4.npz")["rv4"][: len(raw["dates"])][:, [ix[s] for s in raw["syms"]]]
    P = raw; L = V.live_panel(raw, rv); L["high"], L["low"] = raw["high"], raw["low"]; C.clear()
def memo(k, f):
    if k not in C:
        if len(C) > 160: C.pop(next(iter(C)))
        C[k] = f()
    return C[k]
def build(c):
    U = memo(("U", c["n"], c["min_age"]), lambda: S.universe(L, c["n"], c["min_age"])); Z, W = None, 0
    for f, (a, _) in FACT.items():
        if c["w_" + f]:
            x = c["w_" + f] * memo((f, c["p_" + f], c["n"], c["min_age"]), lambda: S.zrank(S.FACTORS[f](L, **{a: c["p_" + f]}), U).fillna(0).where(U)); Z = x if Z is None else Z + x
    if Z is not None: X = S.xs(L, U, Z, c["q"], c["smooth"], c["neutral"]); W = W + S.vol_target(L, X, V.net(L, X), .2, max_gross=10, max_w=1)
    if c["a_trend"]:
        def tr(): u = S.universe(L, c["n_trend"], 60); X = S.trend(L, u, tuple(c["lbs"]), c["short"]); return S.vol_target(L, X, V.net(L, X), .2, max_gross=10, max_w=1)
        W = W + c["a_trend"] * memo(("tr", c["n_trend"], tuple(c["lbs"]), c["short"]), tr)
    return None if isinstance(W, int) else S.vol_target(L, W, V.net(L, W), .2, max_gross=3)
def trial(c):
    W = build(c)
    if W is None: return None
    m = E.mask(P, "train"); x = E.simulate(P, W, band=.2)["net"][m]; sc, yr = score(x, P["dates"][m]); st = E.stats(x)
    return dict(score=float(sc), sharpe=float(st["sharpe"]), mdd=float(st["mdd"]), yrs=[round(float(v), 1) for v in yr], cfg=c)
def logs(): return sorted((json.loads(l) for f in glob.glob(f"{E.D}/bybit_search_*.jsonl") for l in open(f)), key=lambda r: -r["score"])
if __name__ == "__main__":
    if sys.argv[1] == "freeze":
        R = logs(); json.dump(dict(n_trials=len(R), frozen=[r["cfg"] for r in R[:50]]), open("bybit_configs.json", "w"), indent=0); print("froze 50 of", len(R)); sys.exit()
    seed, N = int(sys.argv[1]), int(sys.argv[2]); rng = np.random.default_rng(1000 + seed); t0 = time.time(); J = []
    for _ in range(N):
        c = {k: v[rng.integers(len(v))] for k, v in GRID.items()}
        for f, (a, v) in FACT.items(): c["w_" + f] = [0, 0, .5, 1, 2][rng.integers(5)]; c["p_" + f] = v[rng.integers(len(v))]
        J.append(c)
    J.sort(key=lambda c: (c["n"], c["min_age"], c["n_trend"]))
    with ProcessPoolExecutor(4, initializer=init, initargs=(E.SPLITS["train"][1],)) as ex: R = [r for r in ex.map(trial, J, chunksize=max(1, N // 40)) if r]
    with open(f"{E.D}/bybit_search_{seed}.jsonl", "w") as f: f.writelines(json.dumps(r) + "\n" for r in R)
    R.sort(key=lambda r: -r["score"]); print(len(R), "trials", round(time.time() - t0), "s; median sharpe", round(float(np.median([r["sharpe"] for r in R])), 2))
    for r in R[:4]: print(round(r["score"], 2), round(r["sharpe"], 2), round(r["mdd"], 2), r["yrs"], {k: v for k, v in r["cfg"].items() if v and not (k[:2] == "p_" and not r["cfg"]["w_" + k[2:]])})
