# sixteenth search: a world in which the forecasts are worth less. Every year they have been worth less than the year before, and the app will trade the next one. The prices of the choosing years are changed so that only a share of what the forecasts say comes true (everything else in them stays: crashes, squeezes, costs), and the settings are looked at there too.
# usage: UNI=all a10.py fit | hurdle [SHARE ...] | ...
import sys, time
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z36 as Y, rounds.a3 as A3, engine2 as E2
LAGS = (0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 36, 48)
def parts(X, p):      # what each hour's move beyond Bitcoin's owes to the forecasts of this hour and the ones before (least squares on the stretch, in usual moves)
    G = X["G"]; n, N = p.shape; b = np.where(np.isfinite(G["beta"]), G["beta"], 1.); r = np.nan_to_num(G["r"]); y = (r - b * r[:, [G["btc"]]]) / G["vol"]; k = A3.ready(X, p); mu = np.where(k["ok"], k["mu"], 0.) / np.where(np.isfinite(G["vol"]), G["vol"], 1.); a, e = (int(np.searchsorted(G["t"], pd.Timestamp(X[z]))) for z in "AB"); e = min(e, G["n"]) - 1; edges = list(LAGS) + [72]
    c = np.cumsum(np.vstack([np.zeros((1, N)), mu]), 0); F = []      # the mean forecast of the hours [t - to + 1, t - from]
    for lo, hi in zip(edges, edges[1:]): i1 = np.maximum(np.arange(n) - lo + 1, 0); i0 = np.maximum(np.arange(n) - hi + 1, 0); F.append((c[i1] - c[i0]) / (hi - lo))
    on = np.zeros((n, N), bool); on[a:e] = True; on &= k["ok"] & np.isfinite(y) & (np.abs(y) < 1.); M = np.stack([f[on] for f in F], 1); q = np.clip(y[on], -.5, .5); B = np.linalg.solve(M.T @ M, M.T @ q); return B, sum(w * f for w, f in zip(B, F)) * np.where(np.isfinite(G["vol"]), G["vol"], 0.)
def fade(X, p, share):      # the stretch with `share` of what the forecasts say left in the prices
    if share == 1.: return X
    if "said" not in X: X["said"] = parts(X, p)[1].astype(np.float32)
    G = X["G"]; r = G["r"] - (1 - share) * X["said"]; return {**X, "G": {**G, "r": np.maximum(r, -.95)}}
def worth(V, p, H=60., h=12, prior=10., first=1.):      # what the forecasts have been worth lately against what they were worth on average over the choosing years: slope of the next h hours' move on the forecast, both beyond Bitcoin's, weighted by 1 / usual move squared, half-life H days, known when those hours are over; prior: so many days of the usual slope to begin with
    G = V["G"]; k = A3.ready(V, p); mu = np.where(k["ok"], k["mu"], 0.); b = np.where(np.isfinite(G["beta"]), G["beta"], 1.); r = np.nan_to_num(G["r"]); x = r - b * r[:, [G["btc"]]]; c = np.cumsum(np.vstack([np.zeros((1, x.shape[1])), x]), 0); n = len(x); y = np.zeros_like(x); y[:n - h] = c[h:n] - c[:n - h]; v = np.where(np.isfinite(G["vol"]), G["vol"], 1.); y = np.clip(y / v, -2., 2.) * v; w = 1 / v ** 2; sxy, sxx = (w * mu * y).sum(1), (w * mu * mu).sum(1); lag = h + 1; sxy, sxx = (np.r_[np.zeros(lag), z[:-lag]] for z in (sxy, sxx)); a = .5 ** (1 / (24 * H)); o = np.ones(n); A = B = 0.; typical = 0.; m = 0
    for t in range(n):
        if sxx[t] > 0: m += 1; typical += (sxx[t] - typical) / m; A = a * A + sxy[t]; B = a * B + sxx[t]
        q = prior * 24 * typical; o[t] = (A / USUAL[h] + q * first) / (B + q) if B + q > 0 else 1.
    return o
USUAL = {12: .47, 24: .64}      # set by "slopes": the slope over the choosing years, both stretches together
def _do(j):
    tag, kw, share = j; R = []; add = []; kw = dict(kw); f = kw.pop("change", None); ad = kw.pop("adapt", None)
    for q, X in Z._X.items():
        V = fade(X, A3.P[q], share); p = A3.P[q] if f is None else f(V, A3.P[q]); c = None if ad is None else np.clip(worth(V, p, *ad[:3]), *ad[3]); V2 = V if c is None or ad[4] != "hurdle" else {**V, "G": {**V["G"], "cost": V["G"]["cost"] / c[:, None] ** (ad[5] if ad[5:] else 1.)}}; p = p * c[:, None] if ad is not None and ad[4] == "all" else p; W, K = A3.trade(V2, p, full=True, **kw); R.append(Z.judge(V, W)); a, b = (int(np.searchsorted(X["G"]["t"], pd.Timestamp(X[z]))) for z in "AB"); c = np.ones(len(W)) if c is None else c; add.append(f"worth {c[a:b].mean():.2f} +- {c[a:b].std():.2f}, held {np.abs(W[a:b]).sum(1).mean():.2f}, expects {K[a:b, 0].mean():.2f}, vol {R[-1]['limit'][0].std() * 365 ** .5:.0%}")
    return f"[{share:g}] {tag}", R, " | ".join(add)
def go(J, shares=(1., .5, .3), procs=3, two=True):
    from multiprocessing import get_context
    A3.P = {k: np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float) for k in (1, 2)}; Z._X.update({k: Z.load(k) for k in (1, 2) if k not in Z._X}); [A3.tick(X) for X in Z._X.values()] if any("dear" in k for _, k in J) else None
    for k, X in Z._X.items(): X["said"] = parts(X, A3.P[k])[1].astype(np.float32)
    with get_context("fork").Pool(procs) as Q:
        for tag, R, s in Q.imap(_do, [(t, k, s) for s in shares for t, k in J]): Y.show(tag, R, two); print("      " + s, flush=True)
if __name__ == "__main__":
    t = time.time(); what = sys.argv[1]
    if what == "fit":
        for k in (1, 2):
            X = Z.load(k); p = np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float); B, e = parts(X, p); q = A3.ready(X, p); G = X["G"]; print(k, "an hour's move owed to forecasts", LAGS, "hours old:", (B * 24).round(3), "sum", (B.sum() * 24).round(3), "| spread of what they say an hour, bps", round(float(np.nanstd(e[q["ok"]])) * 1e4, 2), flush=True)
    if what == "hurdle": go([(f"hurdle {k:g}", dict(eta=.02, kap=k)) for k in (1.4, 2., 2.8)], shares=[float(x) for x in sys.argv[2:]] or (.5, .3))
    if what == "slopes":
        P = {k: np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float) for k in (1, 2)}
        for k in (1, 2):
            X = Z.load(k); G = X["G"]; a, b = (int(np.searchsorted(G["t"], pd.Timestamp(X[z]))) for z in "AB"); X["said"] = parts(X, P[k])[1].astype(np.float32)
            for h in (12, 24):
                USUAL[h] = 1.; f = lambda V, H: worth(V, P[k], H, h, 0.)[a + 24 * 20:b]; o = f(X, 60.); print(f"stretch {k}, slope over {h} hours: all {worth(X, P[k], 1e5, h, 0.)[b - 1]:.3f} | of the last 60 days: mean {o.mean():.3f}, spread {o.std():.3f}, 5% {np.quantile(o, .05):.3f} 95% {np.quantile(o, .95):.3f} | 30 days: spread {f(X, 30.).std():.3f} | with half of it left: " + " ".join(f"{q:.3f}" for q in (lambda z: (z.mean(), z.std()))(f(fade(X, P[k], .5), 60.))), flush=True)
    if what == "adapt": L_ = (.25, 1.5); go([("hurdle by what forecasts were worth, 60 days, 12 h", dict(eta=.02, adapt=(60., 12, 10., L_, "hurdle"))), ("the same, 24 h", dict(eta=.02, adapt=(60., 24, 10., L_, "hurdle"))), ("the same, 30 days, 12 h", dict(eta=.02, adapt=(30., 12, 10., L_, "hurdle"))), ("the whole forecast by it, 60 days, 12 h", dict(eta=.02, adapt=(60., 12, 10., L_, "all")))], shares=[float(x) for x in sys.argv[2:]] or (1., .5, .3), two=True)
    if what == "both": H_ = (60., 12, 10., (.25, 1.5), "hurdle", .5); go([("price; hurdle by the root of the worth", dict(eta=.02, adapt=H_)), ("the same, asks 8 + .5 slippage + .5 tick", dict(eta=.02, adapt=H_, dear=(8., .5, .5))), ("the same, asks 5.5 + .5 slippage + 1 tick", dict(eta=.02, adapt=H_, dear=(5.5, .5, 1.))), ("the same, asks 7 + .5 slippage + 1 tick", dict(eta=.02, adapt=H_, dear=(7., .5, 1.)))], shares=[float(x) for x in sys.argv[2:]] or (1., .5, .3), two=True)
    print(round(time.time() - t), "s")
