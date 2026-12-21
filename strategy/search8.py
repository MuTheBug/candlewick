"""Random search on the 8h grid, TRAIN rows only. Same score and same rule as before: average of the top 50.
usage: search8.py SEED SECONDS | freeze"""
import glob, json, sys, time
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd, numba as nb
import engine as E, signals as S, ml
from search import score
FACT = dict(carry=("fund", [1, 3, 7, 14, 30]), dcarry=("dfund", [""]), hi=("hi", [20, 60, 120]), lo=("lo", [20, 60, 120]), mom=("mom", [3, 7, 14, 30, 60]), res=("res", [7, 14, 30, 60]),
            rv=("rv", [5, 20, 60]), clv=("clv", [3, 10, 20]), smooth_=("smooth", [""]), beta=("beta", [""]), age=("age", [""]))
SIGN = dict(carry=-1, dcarry=-1, rv=-1, beta=-1)
GRID = dict(n=[40, 60, 100], q=[0., .2, .4, .6], smooth=[1, 3, 5, 10], min_age=[30, 60], neutral=["beta", "dollar"], a_trend=[0, .25, .5, .75, 1], n_trend=[10, 30, 60],
            lbs=[(5, 10, 20), (10, 20, 40), (20, 40, 80), (10, 20, 40, 80)], short=[0, .5, 1])
G = F = None; M = {}
@nb.njit(cache=True)
def loop(W, r, f, c, band):
    T, N = W.shape; cur = np.zeros(N); H = np.zeros((T, N)); net = np.zeros(T); turn = np.zeros(T); cost = np.zeros(T)
    for t in range(T):
        g = p = k = d = 0.
        for i in range(N):
            x, y = W[t, i], cur[i]
            if abs(x - y) > band * max(abs(x), 1e-9) or x == 0 or np.sign(x) != np.sign(y): d += abs(x - y); k += abs(x - y) * c[t, i]; y = x
            H[t, i] = y; g += y * r[t, i]; p += y * f[t, i]
        net[t] = g - p - k; turn[t] = d; cost[t] = k; e = max(1 + net[t], .05)
        for i in range(N): cur[i] = H[t, i] * (1 + r[t, i]) / e
    return net, turn, cost, H
def sim(G, W, band=.2, mult=1.):
    n, tu, c, H = loop(np.where(G["tradable"], np.nan_to_num(W), 0.).astype(np.float64), G["r"].astype(np.float64), G["pay"].astype(np.float64), ((ml.FEE + G["slip"]) * mult).astype(np.float64), band)
    return dict(net=n, turn=tu, cost=c, gross=np.abs(H).sum(1), W=H)
def slim(G):   # only the coins that can ever be picked
    j = ml.universe(G, 100, 30).any(0); j[[G["btc"], G["eth"]]] = True; N = len(j); sy = G["syms"]
    for k, v in list(G.items()):
        if isinstance(v, pd.DataFrame): G[k] = pd.DataFrame(v.values[:, j])
        elif isinstance(v, np.ndarray) and v.ndim == 2 and v.shape[1] == N: G[k] = v[:, j]
    G["syms"] = sy[j]; G["btc"], G["eth"] = [list(G["syms"]).index(s) for s in ("BTCUSDT", "ETHUSDT")]; return G
def init(end, step=8):
    global G, F
    G = slim(ml.load(end, step)); F = ml.features(G); M.clear()
def memo(k, f):
    if k not in M: M[k] = f()
    return M[k]
def build(c):
    U = memo(("U", c["n"], c["min_age"]), lambda: ml.universe(G, c["n"], c["min_age"])); Z = None; W = 0
    for f, (nm, _) in FACT.items():
        if c["w_" + f]:
            x = memo((f, c["p_" + f], c["n"], c["min_age"]), lambda: np.nan_to_num(S.zrank(SIGN.get(f, 1) * F[f"{nm}{c['p_' + f]}"].values, U).values).astype(np.float32)) * c["w_" + f]; Z = x if Z is None else Z + x
    if Z is not None: W = W + ml.vt(G, ml.book(G, U, Z, c["q"], c["smooth"], c["neutral"]), max_gross=10, max_w=1)
    if c["a_trend"]: W = W + c["a_trend"] * memo(("tr", c["n_trend"], tuple(c["lbs"]), c["short"]), lambda: ml.vt(G, ml.trend(G, ml.universe(G, c["n_trend"], 60), c["lbs"], c["short"]), max_gross=10, max_w=1))
    return None if isinstance(W, int) else ml.vt(G, W)
def draw(rng):
    c = {k: v[rng.integers(len(v))] for k, v in GRID.items()}
    for f, (_, v) in FACT.items(): c["w_" + f] = [0, 0, .5, 1, 2][rng.integers(5)]; c["p_" + f] = v[rng.integers(len(v))]
    return c
def work(a):
    seed, secs = a; rng = np.random.default_rng(seed); t0 = time.time(); R = []; y0 = E.SPLITS["train"][0]; d = pd.date_range(y0, E.SPLITS["train"][1], inclusive="left")
    if G is None: init(E.SPLITS["train"][1])
    while time.time() - t0 < secs:
        c = draw(rng); W = build(c)
        if W is None: continue
        x = ml.daily(G, sim(G, W)["net"], y0, E.SPLITS["train"][1]); sc, yr = score(x, d); st = E.stats(x); R.append(dict(score=float(sc), sharpe=float(st["sharpe"]), mdd=float(st["mdd"]), yrs=[round(float(v), 1) for v in yr], cfg=c))
    return R
def logs(): return sorted((json.loads(l) for f in glob.glob(f"{E.D}/search8_*.jsonl") for l in open(f)), key=lambda r: -r["score"])
if __name__ == "__main__":
    if sys.argv[1] == "freeze": R = logs(); json.dump(dict(n_trials=len(R), frozen=[r["cfg"] for r in R[:50]]), open("configs8.json", "w"), indent=0); print("froze 50 of", len(R)); sys.exit()
    seed, secs = int(sys.argv[1]), float(sys.argv[2])
    with ProcessPoolExecutor(4) as ex: R = [r for q in ex.map(work, [(seed * 100 + i, secs) for i in range(4)]) for r in q]
    open(f"{E.D}/search8_{seed}.jsonl", "w").writelines(json.dumps(r) + "\n" for r in R); R.sort(key=lambda r: -r["score"])
    print(len(R), "trials; median sharpe", round(float(np.median([r["sharpe"] for r in R])), 2))
    for r in R[:6]: print(round(r["score"], 2), round(r["sharpe"], 2), round(r["mdd"], 2), r["yrs"], {k: v for k, v in r["cfg"].items() if v and not (k[:2] == "p_" and not r["cfg"]["w_" + k[2:]])})
