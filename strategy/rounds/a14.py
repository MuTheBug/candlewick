# sixteenth search: what learning as it goes earns. 2022, 2023 and 2024 traded with the models of each January (a) as they are, (b) learning (a13.py), (c) fitted anew every month as in the tests so far.
# usage: UNI=all a14.py [FIRST SET]
import sys, time, os
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z41 as T, rounds.a3 as A3, engine2 as E2
D = Z.D; YR = {1: (2022, 2023), 2: (2024,)}; TREES = (("qm8", 8), ("qn8", 8), ("qm12", 12), ("qn12", 12))
def piece(k, q, name, yr, way): z = np.load(f"{D}/a13/{q}_{name}_{yr}_{way}.npz"); return z["at"], z["p"]
_C = {}
def where(X, h):      # hour and coin of each row of a phase on the stretch, -1 where it is not there
    if (X["end"], X["A"], h) not in _C:
        _, z = Z.rows(X, h); ix = {s: i for i, s in enumerate(X["syms0"])}; to = np.full(len(ix), -1); to[np.where(X["keep"])[0]] = np.arange(X["keep"].sum()); c = np.array([to[ix[s]] if s in ix else -1 for s in z["syms"]]); ti, ci = z["ti"] - X["lo"], c[z["ci"]]; ci[(ti < 0) | (ti >= X["G"]["n"])] = -1; _C[X["end"], X["A"], h] = ti, ci
    return _C[X["end"], X["A"], h]
def part(X, k, name, way, scale=1.):      # one model's forecasts on the stretch, as a day's rate
    if (k, name, way) not in _C:
        o = np.full(X["G"]["U"].shape, np.nan, np.float32)
        for h in range(4):
            ti, ci = where(X, h)
            for yr in YR[k]: at, p = piece(k, h, name, yr, way); m = np.isfinite(p) & (ci[at] >= 0); o[ti[at[m]], ci[at[m]]] = p[m] * scale
        _C[k, name, way] = o
    return _C[k, name, way]
def mix(X, k, trees, nets, jump, base):      # ways of the trees, of the networks and of the model of jumps; base: the forecasts of the months before
    t = np.mean([part(X, k, n, trees, (24 / h) ** .5) for n, h in TREES], 0); p = .5 * t + .5 * part(X, k, "nets", nets) + part(X, k, "qj24", jump); return np.where(np.isfinite(p), p, base)
def years(d): return {y: d[str(y)] for y in (2022, 2023, 2024) if str(y) in d.index.strftime("%Y").unique()}
def line(tag, R):      # R: {rule: daily results, both stretches}
    print(f"{tag[:62]:62s} " + " || ".join(f"{n}: " + " | ".join("%s %+.1f%% %.2f %.0f%%" % (y, *(v * s for v, s in zip(Z.stats(x), (100, 1, 100)))) for y, x in {**years(d), "ALL": d["2022":]}.items()) for n, d in R.items()), flush=True)
def _do(j):
    tag, f, kw = j; R = {}
    for k, X in Z._X.items():
        for n, r in Z.judge(X, A3.trade(X, _P[k][f], **kw)).items(): R.setdefault(n, []).append(r[0])
    return tag, {n: pd.concat(v) for n, v in R.items()}
_P = {1: {}, 2: {}}
def go(J, procs=3):
    from multiprocessing import get_context
    with get_context("fork").Pool(procs) as Q: [line(*r) for r in Q.imap(_do, J)]
if __name__ == "__main__":
    t = time.time(); W = {"the models of each January, as they are": ("0:4", "0", "0:4"), "learning: trees 1e-5, networks a1e-4": ("1e-5:4", "a1e-4", "1e-5:4"), "learning: trees 3e-6 from every hour, networks a1e-4": ("3e-6:1", "a1e-4", "3e-6:1"), "learning: trees 1e-5, networks .03": ("1e-5:4", "0.03", "1e-5:4"), "learning, but not the jumps": ("1e-5:4", "a1e-4", "0:4")}
    for k in (1, 2):
        X = Z._X[k] = Z.load(k); b = np.load(f"{D}/a1_{k}.npz")["p"]; _P[k]["anew every month"] = b.astype(float)
        for n, w in W.items(): _P[k][n] = mix(X, k, *w, b).astype(float)
    print("made", round(time.time() - t), "s", flush=True); go([(f"{n}{'; price' if e else ''}", n, dict(eta=e)) for e in (0., .02) for n in ["anew every month"] + list(W)]); print(round(time.time() - t), "s")
