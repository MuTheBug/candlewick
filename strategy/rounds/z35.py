# fifteenth search: how much risk when. Does the book earn more on days for which it expects more, and is its risk better known from the correlations than from its own past? 2021-07..2024-12. usage: UNI=all z35.py look | scale | shorts
import sys, time
import numpy as np, pandas as pd, numba as nb, rounds.z33 as Z, rounds.z14 as Z14, rounds.z16 as Z16, rounds.z1 as Z1, engine2 as E2, limits as L, second_trade as ST
N4 = "qmplace_net0+qmplace_net1+qm24place_net2+qm24place_net3"; T8 = "qm_y8+qn_y8+qm_y12+qn_y12+qm_y24+qm_e24"; MIX = T8 + "+" + N4; FLOOR = 1.5e6
@nb.njit(cache=True, parallel=True)
def ahead(W, mu, v, C, t0, lam):      # what the book expects to earn in a day and how much it expects to move in a day, every hour
    T, N = W.shape; e, s = np.zeros(T), np.zeros(T)
    for t in nb.prange(t0, T):
        c = C[(t - t0) // 24]; a = np.where(W[t] != 0)[0]
        for i in a:
            e[t] += W[t, i] * mu[t, i]; x = W[t, i] * v[t, i]
            for j in a: s[t] += x * W[t, j] * v[t, j] * (1. if i == j else lam * c[i, j])
    return e, np.sqrt(np.maximum(s, 0))
def inside(X, p, least=FLOOR):
    G = X["G"]; U = Z1.universe(G, 400, least); mu, ok, v = E2.neutral(G, np.where(U, p, np.nan) * G["vol"]); return np.where(ok, mu, 0.), np.where(np.isfinite(G["vol"]), G["vol"], 0.)
def smooth(x, h): return pd.Series(x).ewm(halflife=h, min_periods=24).mean().values
if __name__ == "__main__":
    t = time.time(); F = {}; W = {}; f = lambda X: F[X["end"]]
    for k in (1, 2): X = Z._X[k] = Z.load(k); F[X["end"]] = Z.forecast(X, MIX)
    if sys.argv[1] == "look":
        for k, X in Z._X.items():
            G = X["G"]; p = f(X); w = Z.weights(X, p, least=FLOOR); mu, v = inside(X, p); C, t0 = X["M"]; e, s = ahead(w, mu, v, C, t0, 1.); net = L.run(G, w, *X["P"]["limit"], .2, 1)[0]; a = int(np.searchsorted(G["t"], pd.Timestamp(X["A"]))); n = G["n"]; h = np.arange(a, n - 24, 24); r = np.array([net[i + 1:i + 25].sum() for i in h]); E, S = e[h], s[h]; own = pd.Series(net).rolling(24 * 30).std().values[h] * 24 ** .5
            print("stretch", k, "days", len(h), "gross %.1f" % np.abs(w[a:]).sum(1).mean(), "expects %.2f%% a day, makes %.2f%%; expects to move %.2f%%, moves %.2f%%" % (E.mean() * 100, r.mean() * 100, (S ** 2).mean() ** .5 * 100, r.std() * 100))
            for n_, x in (("expected Sharpe", E / S), ("expected move", S), ("expected profit", E), ("own past move", own)):
                q = np.argsort(np.argsort(x)) * 5 // len(x); print(f"  {n_:17s}", " | ".join("%.3f: %+.2f%% a day, moves %.2f%%, Sharpe %.1f" % (x[q == i].mean(), r[q == i].mean() * 100, r[q == i].std() * 100, r[q == i].mean() / r[q == i].std() * 365 ** .5) for i in range(5)))
            l = np.abs(r); g = np.isfinite(own) & (S > 0); print("  size of the day's profit or loss against: expected move %.2f, own past %.2f (rank correlation)" % tuple(pd.Series(l[g]).corr(pd.Series(z[g]), method="spearman") for z in (S, own)))
    if sys.argv[1] == "scale":
        def scaled(X, a, b, h=24):      # a: how far the risk follows the expected Sharpe (0: not), b: how far it is measured by the correlations instead of the own past (0: not)
            G = X["G"]; p = f(X); key = X["end"]
            if key not in W: w = Z.weights(X, p, least=FLOOR); mu, v = inside(X, p); W[key] = (w, *ahead(w, mu, v, *X["M"], 1.))
            w, e, s = W[key]; g = np.where(s > 0, e / np.maximum(s, 1e-9), np.nan); q = smooth(g, h); usual = pd.Series(g).rolling(24 * 365, min_periods=24 * 30).mean().shift(1).values; k = np.nan_to_num((q / usual) ** a, nan=1.); sm = smooth(s, h); us = pd.Series(s).where(s > 0).rolling(24 * 365, min_periods=24 * 30).mean().shift(1).values; k = k * np.nan_to_num((us / sm) ** b, nan=1.); k = np.clip(k, .4, 2.); return w * k[:, None]
        Z.go([(f"risk x expected Sharpe^{a:g}, / expected move^{b:g}, {h:g} h", lambda X, a=a, b=b, h=h: scaled(X, a, b, h)) for a, b, h in ((0, 0, 24), (.5, 0, 24), (1, 0, 24), (1.5, 0, 24), (0, .5, 24), (0, 1, 24), (.5, .5, 24), (1, 1, 24), (1, 0, 72), (1, 0, 6))])
    if sys.argv[1] == "shorts":
        def count(X): return Z1.universe(X["G"], 400, FLOOR).sum(1)
        def tr(X, c, a, w=.25):      # a coin sold short at most c x (100 / number of coins)^a of the account
            G = X["G"]; p = f(X); U = Z1.universe(G, 400, FLOOR); mu, ok0, v = E2.neutral(G, np.where(U, p, np.nan) * G["vol"]); m4 = ((np.arange(G["n"]) + 1) % 4 == 0)[:, None]; wish = np.where(ok0 & m4, mu / (ST.RISK * v ** 2), 0.); ke = E2.scale(G, wish); want = np.where(ke[:, None] > 0, X["bk"] / np.maximum(ke, 1e-9)[:, None], 0.); ok = (ok0 | (np.abs(want) > 0)) & np.isfinite(G["pf"]) & np.isfinite(G["vol"]); vv = np.where(np.isfinite(G["vol"]), G["vol"], 1.); mj = E2.major(G); n = np.maximum(U.sum(1), 1); sh = (c * (100 / n) ** a)[:, None] * np.ones(p.shape); C, t0 = X["M"]
            return Z14.joint(np.where(ok0, mu, 0.), want, .35, vv, G["cost"], G["r"], G["pay"], ok, C, 24, t0, .7, 1.4 * .65, ST.RISK, 1, w * np.ones(p.shape), np.where(mj, w, sh), .4, 5., 60).astype(float)
        Z.go([(f"shorts to {c:.1%} x (100 / coins)^{a:g}, longs to {w:.0%}", lambda X, c=c, a=a, w=w: tr(X, c, a, w)) for c, a, w in ((.05, 0, .25), (.05, .5, .25), (.05, 1., .25), (.06, .5, .25), (.08, .5, .25), (.04, .5, .25), (.05, .5, .1), (.05, .5, .15))])
    print(round(time.time() - t), "s")
