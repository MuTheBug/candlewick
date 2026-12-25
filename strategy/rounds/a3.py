# sixteenth search: the cap on all positions inside the optimiser. Until now a book over 5 times the account is cut in every position alike; here a price on every dollar held rises while the book is over the cap and falls while it is under it, so that what earns least for its size goes first.
# usage: UNI=all a3.py cap | ...
import sys, time
import numpy as np, pandas as pd, numba as nb, rounds.z33 as Z, rounds.z36 as Y, rounds.z41 as T, rounds.a1 as A, rounds.z1 as Z1, engine2 as E2, limits as L, second_trade as ST
@nb.njit(cache=True)
def best(h, v, c, l, w0):      # the lowest of v w^2 / 2 - h w + c |w - w0| + l |w|
    if l <= 0.: x1 = (h - c) / v; x2 = (h + c) / v; return x1 if w0 < x1 else (x2 if w0 > x2 else w0)
    if w0 == 0.: g = abs(h) - l - c; return 0. if g <= 0 else (g / v if h > 0 else -g / v)
    s = 1. if w0 > 0 else -1.; H = h * s; W = abs(w0)      # seen from w0's side: c |w - W| + l |w|
    up = (H - l - c) / v
    if up > W: return s * up
    dn = (H - l + c) / v
    if dn >= W: return w0
    if dn > 0: return s * dn
    ot = (H + l + c) / v
    return s * ot if ot < 0 else 0.
@nb.njit(cache=True)
def joint(mu, want, share, sg, cost, r, pay, ok, C, per, t0, lam, kap, g, capl, caps, target, mg, sweeps, a, S0, hs, lo, hi, days, eta, top, first=0., early=True):      # z36.joint (every hour, no `b`) with the price: eta: how fast it moves (share of a usual forecast an hour, per 100% over the cap); top: its most, in usual forecasts. For the app's replay of 60 days (rounds/f1.py), first: the scale the limits go by until its own past risk is known (0: no limits, as tested); early: the price moves by that scale meanwhile
    T, N = mu.shape; w = np.zeros(N); E = np.zeros((T, N), np.float32); st = np.zeros(6); al = 1 - np.exp(-np.log(2.) / (6 * days)); ann = np.sqrt(365. * 6); x1 = np.nan; x2 = np.nan; blk = 0.; on = False; w0 = np.zeros(N); e = np.zeros(N); u = np.zeros(N); m = np.zeros(N); K = np.zeros((T, 5)); As = 1 - np.exp(-np.log(2.) / hs); s1 = 0.; s0 = 0.; f = 1.; k0 = 0.; price = 0.; usual = 0.
    for t in range(t0, T):
        if (t + 1) % 4 == 0:
            if x2 == x2: E2._ewm(st, x2, al)
            x2 = x1; x1 = blk if on else np.nan; blk = 0.; on = False; v = E2._sd(st, 120) * ann; k0 = min(target / v, 1e3) if v == v and v > 0 else 0.
        k = k0 * f; act = np.where(ok[t] | (w != 0))[0]; q = 1 / k if k > 0 else 1 / (first * f) if first > 0 else 1e9; c = C[(t - t0) // per]; tot = 0.; cnt = 0
        for i in act:
            if not ok[t, i]: w[i] = 0.
            elif mu[t, i] != 0.: tot += abs(mu[t, i]); cnt += 1
        if cnt: usual = tot / cnt if usual == 0. else usual + .01 * (tot / cnt - usual)
        for i in act: w0[i] = w[i]
        for i in act:
            x = w[i] * sg[t, i]; y = want[t, i] * sg[t, i]
            for j in act:
                if j != i: z = lam * c[i, j] * sg[t, j]; x += z * w[j]; y += z * want[t, j]
            u[i] = x; m[i] = (1 - share) * mu[t, i] + share * g * sg[t, i] * y
        l = price * usual
        for _ in range(sweeps):
            big = 0.
            for i in act:
                if not ok[t, i]: continue
                si = sg[t, i]; v = g * si * si; h = m[i] - g * si * (u[i] - w[i] * si); x = best(h, v, kap * cost[t, i], l, w0[i]); x = min(max(x, -caps[t, i] * q), capl[t, i] * q); d = x - w[i]
                if d != 0.:
                    big = max(big, abs(d) * si); w[i] = x; u[i] += d * si
                    for j in act:
                        if j != i: u[j] += lam * c[i, j] * si * d
            if big < 1e-6: break
        ex = 0.; va = 0.
        for i in act: ex += w[i] * mu[t, i]; va += w[i] * sg[t, i] * (w[i] * sg[t, i] + (u[i] - w[i] * sg[t, i]) / lam)
        if va > 0: sd = va ** .5; s1 += As * (ex / sd - s1); s0 += As * (1 - s0); S = s1 / s0; f = min(max((max(S, 0.) / S0) ** a, lo), hi); K[t, 0] = S; K[t, 1] = sd; K[t, 2] = f
        k = k0 * f; gr = 0.
        for i in range(N): e[i] = min(max(w[i] * k, -caps[t, i]), capl[t, i]); gr += abs(e[i])
        if k > 0: price = min(max(price + eta * (gr / mg - 1), 0.), top)
        elif first > 0 and early:
            gv = 0.
            for i in range(N): gv += abs(min(max(w[i] * first * f, -caps[t, i]), capl[t, i]))
            price = min(max(price + eta * (gv / mg - 1), 0.), top)
        K[t, 3] = price; K[t, 4] = gr; h = min(1., mg / max(gr, 1e-9))
        for i in range(N): E[t, i] = e[i] * h
        for i in range(N):
            if w[i] != 0: blk += w[i] * (r[t, i] - pay[t, i]); on = True; w[i] *= 1 + r[t, i]
    return E, K
def ready(X, p, share=.2, kap=1.4, target=.4, mg=5., wide=.25, short=.05, by=.5, least=1.5e6, top=400, lam=.7, a=1., S0=.65, hs=24., lo=.4, hi=2., days=30., dear=None):      # what the optimiser needs, as in z36.trade; dear: (a, b, c): a trade is asked to bring back a + b x slippage counted + c x tick, all in bps, instead of the market's fee + slippage
    G = X["G"]; g = ST.RISK; U = Z1.universe(G, top, least); mu, ok0, v = E2.neutral(G, np.where(U, p, np.nan) * G["vol"]); m4 = ((np.arange(G["n"]) + 1) % 4 == 0)[:, None]; wish = np.where(ok0 & m4, mu / (g * v ** 2), 0.); ke = E2.scale(G, wish); bk = X["bk"]; want = np.where(ke[:, None] > 0, bk / np.maximum(ke, 1e-9)[:, None], 0.); ok = (ok0 | (np.abs(want) > 0)) & np.isfinite(G["pf"]) & np.isfinite(G["vol"]); vv = np.where(np.isfinite(G["vol"]), G["vol"], 1.); mj = E2.major(G); n = np.maximum(U.sum(1), 1); sh = (short * (100 / n) ** by)[:, None] * np.ones(p.shape); C, t0 = X["M"]
    return dict(mu=np.where(ok0, mu, 0.), want=want, share=share, sg=vv, cost=G["cost"] if dear is None else ((dear[0] + dear[1] * (G["cost"] - L.TAKER) * 1e4 + dear[2] * np.minimum(tick(X), 30.)) * 1e-4), r=G["r"], pay=G["pay"], ok=ok, C=C, per=24, t0=t0, lam=lam, kap=kap * (1 - share), g=g, capl=wide * np.ones(p.shape), caps=np.where(mj, wide, sh), target=target, mg=mg, sweeps=60, a=a, S0=S0, hs=hs, lo=lo, hi=hi, days=days)
def tick(X):      # the smallest step of each coin's price, in bps of it, by month
    if "tick" not in X:
        G = X["G"]; m = pd.DatetimeIndex(G["t"]).strftime("%Y-%m").values; o = np.full(G["pf"].shape, np.nan, np.float32)
        for q in np.unique(m):
            k = m == q
            for i, s in enumerate(G["syms"]):
                f = f"{L.HOME}/lim/{s}_{q}.npz"
                if __import__("os").path.exists(f): o[k, i] = float(np.load(f)["tick"])
        X["tick"] = np.nan_to_num(o / G["pf"] * 1e4, nan=2.).astype(np.float32)
    return X["tick"]
def trade(X, p, eta=0., top_=2., full=False, first=0., early=True, **k): E, K = joint(**ready(X, p, **k), eta=eta, top=top_, first=first, early=early); return (E.astype(float), K) if full else E.astype(float)
def _do(j):
    tag, k = j; R = []; add = []
    for q, X in Z._X.items():
        W, K = trade(X, P[q], full=True, **k); R.append(Z.judge(X, W)); a, b = (int(np.searchsorted(X["G"]["t"], pd.Timestamp(X[z]))) for z in "AB"); add.append(f"held {np.abs(W[a:b]).sum(1).mean():.2f}, wished {np.nanmean(K[a:b, 4]):.1f}, price {K[a:b, 3].mean():.2f}, vol {R[-1]['limit'][0].std() * 365 ** .5:.0%}")
    return tag, R, " | ".join(add)
def go(J, procs=3):
    from multiprocessing import get_context
    global P; P = {k: np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float) for k in (1, 2)}; Z._X.update({k: Z.load(k) for k in (1, 2) if k not in Z._X}); [tick(X) for X in Z._X.values()] if any("dear" in k for _, k in J) else None
    with get_context("fork").Pool(procs) as Q:
        for tag, R, s in Q.imap(_do, J): Y.show(tag, R); print("      " + s, flush=True)
if __name__ == "__main__":
    t = time.time()
    if sys.argv[1] == "check":      # without the price: the same positions as z36.py
        X = Z.load(2); z = np.load(f"{Z.D}/a1_2.npz"); W = trade(X, z["p"].astype(float)); print("largest difference to z36.py:", np.abs(W - z["W"]).max())
    if sys.argv[1] == "cap": go([("as now", {}), ("price, moving 2% an hour", dict(eta=.02)), ("price, moving 5% an hour", dict(eta=.05)), ("price, moving 1% an hour", dict(eta=.01)), ("as now, cap 7", dict(mg=7.)), ("price 2% an hour, risk x0.85", dict(eta=.02, target=.34))])
    if sys.argv[1] == "dear": go([(f"asks {d[0]:g} + {d[1]:g} x slippage + {d[2]:g} x tick", dict(eta=.02, dear=d)) for d in ((5.5, 1., 0.), (9., .5, 0.), (11., .25, 0.), (8., .5, .5), (5.5, .5, 1.), (7., .25, 1.))])
    print(round(time.time() - t), "s")
