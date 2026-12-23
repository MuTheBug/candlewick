# fourteenth search: the risk of the whole book instead of coin by coin, now that trades cost half and there are twice as many coins. usage: UNI=all z14.py SET[+...]
import os, sys; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, numba as nb, limits as L, engine2 as E2, second_trade as ST, rounds.z1 as Z1, rounds.z11 as Z11
from rounds.z1 import A, B
@nb.njit(cache=True)
def joint(mu, want, share, sg, cost, r, pay, ok, C, per, t0, lam, kap, g, step, capl, caps, target, mg, sweeps):      # as z1.whole; the risk counted between two coins is lam times their correlation C (one matrix per `per` hours from row t0 on); want: the daily book's positions, share: its part
    T, N = mu.shape; w = np.zeros(N); E = np.zeros((T, N), np.float32); st = np.zeros(6); al = 1 - np.exp(-np.log(2.) / 180); ann = np.sqrt(365. * 6); k = 0.; x1 = np.nan; x2 = np.nan; blk = 0.; on = False; w0 = np.zeros(N); e = np.zeros(N); u = np.zeros(N); m = np.zeros(N)
    for t in range(t0, T):
        if (t + 1) % 4 == 0:
            if x2 == x2: E2._ewm(st, x2, al)
            x2 = x1; x1 = blk if on else np.nan; blk = 0.; on = False; v = E2._sd(st, 120) * ann; k = min(target / v, 1e3) if v == v and v > 0 else 0.
        if (t + 1) % step == 0:
            act = np.where(ok[t] | (w != 0))[0]; q = 1 / k if k > 0 else 1e9; c = C[(t - t0) // per]
            for i in act:
                if not ok[t, i]: w[i] = 0.
            for i in act: w0[i] = w[i]
            for i in act:
                a = w[i] * sg[t, i]; b = want[t, i] * sg[t, i]
                for j in act:
                    if j != i: z = lam * c[i, j] * sg[t, j]; a += z * w[j]; b += z * want[t, j]
                u[i] = a; m[i] = (1 - share) * mu[t, i] + share * g * sg[t, i] * b
            for _ in range(sweeps):
                big = 0.
                for i in act:
                    if not ok[t, i]: continue
                    si = sg[t, i]; v = g * si * si; h = m[i] - g * si * (u[i] - w[i] * si); a = (h - kap * cost[t, i]) / v; b = (h + kap * cost[t, i]) / v; x = a if w0[i] < a else (b if w0[i] > b else w0[i]); x = min(max(x, -caps[t, i] * q), capl[t, i] * q); d = x - w[i]
                    if d != 0.:
                        big = max(big, abs(d) * si); w[i] = x; u[i] += d * si
                        for j in act:
                            if j != i: u[j] += lam * c[i, j] * si * d
                if big < 1e-6: break
        gr = 0.
        for i in range(N): e[i] = min(max(w[i] * k, -caps[t, i]), capl[t, i]); gr += abs(e[i])
        f = min(1., mg / max(gr, 1e-9))
        for i in range(N): E[t, i] = e[i] * f
        for i in range(N):
            if w[i] != 0: blk += w[i] * (r[t, i] - pay[t, i]); on = True; w[i] *= 1 + r[t, i]
    return E
def matrices(G, start, hl=180, s=.4, every=6, low=0.):      # correlations of the 4-hour moves up to the decision, one matrix a day from `start` on; coins outside the universe: 0; low: smallest eigenvalue allowed (estimated pair by pair they need not fit together)
    import second as S2
    from joblib import Parallel, delayed
    v = G["vol"]; r4 = G["r4"]; vl = np.vstack([np.full((1, r4.shape[1]), np.nan), v[3::4][:-1]]) * 6 ** -.5; live = np.isfinite(r4) & np.isfinite(vl); z = np.where(live, np.clip(r4 / vl, -5, 5), 0.); N = z.shape[1]; S, W = np.zeros((N, N)), np.zeros((N, N)); t0 = int(np.searchsorted(G["t"], pd.Timestamp(start))); q = 0; days = range(t0 + 3, G["n"], 4 * every); out = np.zeros((len(days), N, N), np.float32)
    for d, t in enumerate(days):
        while q <= (t + 1) // 4 - 1: S2.add(S, W, z[q], live[q], .5 ** (1 / hl)); q += 1
        act = np.where(G["U"][t:t + 4 * every].any(0))[0]
        if len(act) > 4: c = S2.shape(S, W, act, s); out[d][np.ix_(act, act)] = E2.mend(c, low) if low else c
    return out, t0
def trade(G, bk, p, U, C, t0, lam, share=.5, kap=.7, target=.4, mg=5., wide=.25, short=.05, cost=None):
    mu, ok0, v = E2.neutral(G, np.where(U, p, np.nan) * G["vol"]); wish = np.where(ok0, mu / (ST.RISK * v ** 2), 0.); ke = E2.scale(G, wish); want = np.where(ke[:, None] > 0, bk / np.maximum(ke, 1e-9)[:, None], 0.); ok = (ok0 | (np.abs(want) > 0)) & np.isfinite(G["pf"]) & np.isfinite(G["vol"]); vv = np.where(np.isfinite(G["vol"]), G["vol"], 1.); mj = E2.major(G); f = np.ones(p.shape)
    return joint(np.where(ok0, mu, 0.), want, share, vv, G["cost"] if cost is None else cost, G["r"], G["pay"], ok, C, 24, t0, lam, kap * (1 - share), ST.RISK, 4, wide * f, np.where(mj, wide, short * f), target, mg, 60).astype(float)
if __name__ == "__main__":
    import time; t = time.time(); what = sys.argv[1]; G, bk, P = Z11.start(); p = E2.onto(G, Z1.rows(), Z11.grab(sys.argv[2].split("+"))); U = Z1.universe(G, 400, 3e6); us = Z1.universe(G, 100, 1e7); J = []
    if what == "first": C, t0 = matrices(G, "2021-01-01"); J = [("coin by coin, > $3M, 5x", lambda: Z1.trade(G, bk, p, U, mg=5.))] + [(f"together x{lam:g}, > $3M, {mg:g}x", lambda lam=lam, mg=mg: trade(G, bk, p, U, C, t0, lam, mg=mg)) for lam in (0., .25, .5) for mg in (5.,)] + [("coin by coin, 100 > $10M, 3x", lambda: Z1.trade(G, bk, p, us)), ("together x0.5, 100 > $10M, 3x", lambda: trade(G, bk, p, us, C, t0, .5, mg=3.))]
    if what == "shape":      # how the correlations are made
        for hl, s in ((180, .4), (180, .2), (180, .7), (90, .4), (360, .4)): M = matrices(G, "2021-01-01", hl, s, low=.05); J += [(f"half-life {hl // 6}d, {s:.0%} one movement, x{lam:g}", lambda M=M, lam=lam: trade(G, bk, p, U, *M, lam)) for lam in ((.5, .7, .85, 1.) if (hl, s) == (180, .4) else (.7,))]
        print(round(time.time() - t), "s", flush=True)
    if what == "size":
        M = matrices(G, "2021-01-01", low=.05); J = [(f"together x{lam:g}, gross <= {mg:g}, shorts {sh:.0%}, hurdle {kap:g}, book {q:.0%}", lambda lam=lam, mg=mg, sh=sh, kap=kap, q=q: trade(G, bk, p, U, *M, lam, mg=mg, short=sh, kap=kap, share=q)) for lam, mg, sh, kap, q in ((.6, 3., .05, .7, .5), (.6, 4., .05, .7, .5), (.6, 7., .05, .7, .5), (.6, 5., .05, .4, .5), (.6, 5., .05, 1., .5), (.6, 5., .05, .7, 0.), (.6, 5., .05, .7, .25), (.6, 5., .05, .7, .35), (.6, 5., .05, .7, .65))]
    if what == "sets":      # z14.py sets SET SET ...: which forecasts earn most when sized together
        M = matrices(G, "2021-01-01", low=.05); J = [(f"{a[:52]}", lambda a=a: trade(G, bk, E2.onto(G, Z1.rows(), Z11.grab(a.split("+"))), U, *M, .7, share=.35, kap=1.)) for a in sys.argv[2:]]
    Z1.go(G, P, J); print(round(time.time() - t), "s")
