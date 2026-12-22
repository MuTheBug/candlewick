# eighth search, C on the old years: 1 holding longer, 2 ranking against trend, 3 the 50 settings picked again with the old years counted (writes configs_repick.json)
import json, sys, numpy as np, pandas as pd, old as O, engine as E, bybit_search as B
from concurrent.futures import ProcessPoolExecutor
def score(c):
    if B.L is None: B.init(None)
    W = B.build({**c, **O.NOFUND})
    if W is None: return None
    x = O.held(E.simulate(B.P, W, band=.2)["net"]); y = [min(O.sr(x[a:b]), 3.) for a, b in (("2017-12-01", "2018-12-31"), ("2019-01-01", "2019-12-31"), ("2020-01-01", "2020-06-30"))]; return float(np.mean(y) - .5 * np.std(y)), O.sr(x["2017-12-01":"2020-06-30"])
def hold(W, H): return pd.DataFrame(np.nan_to_num(W)).rolling(H, min_periods=1).mean().values
if __name__ == "__main__":
    assert O.OLD; part = sys.argv[1]
    if part in ("knobs", "all"):
        R = O.books({"trend x0.5": {**O.NOFUND, "trend_x": .5}, "trend x1 (now)": O.NOFUND, "trend x2": {**O.NOFUND, "trend_x": 2.}}, workers=3); O.init(); print("all, first half, second half")
        for k, w in R.items(): O.line(k, E.simulate(O.D.P, O.fin(w), band=.2)["net"])
        for H in (1, 3, 5, 10):
            s = E.simulate(O.D.P, O.fin(hold(R["trend x1 (now)"], H)), band=.2); O.line(f"holding the mean of {H} books, turnover {s['turn'][150:].mean():.2f}", s["net"])
    if part in ("repick", "all"):
        T = B.logs() if not O.OLD else sorted((json.loads(l) for i in (1, 2, 3) for l in open(f"data/bybit_search_{i}.jsonl")), key=lambda r: -r["score"])
        J = sorted(range(len(T)), key=lambda i: (T[i]["cfg"]["n"], T[i]["cfg"]["min_age"], T[i]["cfg"]["n_trend"]))
        with ProcessPoolExecutor(4) as ex: Z = dict(zip(J, ex.map(score, [T[i]["cfg"] for i in J], chunksize=40)))
        k = [i for i in range(len(T)) if Z[i] is not None]; o = np.array([Z[i][0] for i in k]); n = np.array([T[i]["score"] for i in k]); so = np.array([Z[i][1] for i in k]); sn = np.array([T[i]["sharpe"] for i in k]); ro, rn = (pd.Series(-v).rank().values for v in (o, n)); print(len(T), "trials,", len(k), "with something left without funding | median Sharpe in the old years", round(float(np.median(so)), 2), "| rank correlation of the scores, old years against 2020-2023:", round(float(np.corrcoef(ro, rn)[0, 1]), 2))
        top = np.argsort(rn)[:50]; print("the 50 now in the app: median Sharpe in the old years", round(float(np.median(so[top])), 2), "share above the median trial", round(float((so[top] > np.median(so)).mean()), 2)); pick = np.argsort((ro + rn) / 2)[:50]; print("picked again:", "median old", round(float(np.median(so[pick])), 2), "median 2020-2023", round(float(np.median(sn[pick])), 2), "| shared with the app's 50:", len(set(pick) & set(top)))
        json.dump(dict(n_trials=len(k), frozen=[T[k[i]]["cfg"] for i in pick]), open("configs_repick.json", "w"), indent=0)
