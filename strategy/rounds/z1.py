# fourteenth search, on 2021-07..2023-12 only: the app 0.24.0's forecasts traded on more coins. usage: UNI=wide z1.py costs | z1.py more | ...
import os, sys; os.environ.setdefault("UNI", "wide")
import numpy as np, pandas as pd, numba as nb, limits as L, engine2 as E2, second_trade as ST
A, B = "2021-07-01", "2024-01-01"; D = E2.D; T_, N_ = ("y12", "y24", "y48", "e12", "e24", "e48"), ("net0", "net1", "net2", "net3")
def costs(G, first=2):
    f = f"{D}/z1_costs{'' if first == 2 else first}{E2.KEEP}.npz"
    if not os.path.exists(f): (b1, s1), (b2, s2) = L.matrix(G, A, B, [(0., 1, 15, 0.), (0., 1, 15, 2e-4)], first=first); np.savez(f, b1=b1.astype(np.float32), s1=s1.astype(np.float32), b2=b2.astype(np.float32), s2=s2.astype(np.float32))
    z = np.load(f); return {"limit": (z["b1"].astype(float), z["s1"].astype(float)), "2 bps through": (z["b2"].astype(float), z["s2"].astype(float))}
def first_engine(G):
    from rounds.v7 import mixed
    e = np.load(f"{D}/relearn_{B}.npz", allow_pickle=True); return E2.onto(G, {k: e[k] for k in ("ti", "ci", "syms")}, mixed())
def rows(): z = np.load(f"{D}/{'s2a' if E2.KEEP else 's2'}_{B}_rows.npz", allow_pickle=True); return {k: z[k] for k in ("ti", "ci", "syms")}
def second_engine(G, v=""): g = lambda L_: np.mean([np.load(f"{D}/s2_{B}{v}_{n}.npy") for n in L_], 0); return E2.onto(G, rows(), .5 * g(T_) + .5 * g(N_))
def both(p1, p2): return np.where(np.isfinite(p1) & np.isfinite(p2), .5 * p1 + .5 * p2, np.where(np.isfinite(p2), p2, p1))
def universe(G, top, least): ok = G["U"] & (G["adv"] >= least); rk = np.where(ok, -G["adv"], np.inf).argsort(1).argsort(1); return ok & (rk < top)
@nb.njit(cache=True)
def whole(mu, sg, cost, r, pay, ok, kap, g, step, capl, caps, target, mg, sweeps, be, sm, lam):      # as engine2.whole, with a limit for each coin (long, short) and, with lam, the risk of what moves all coins together: be: how much a coin moves with the others, sm: how much they all move in a day
    T, N = mu.shape; w = np.zeros(N); E = np.zeros((T, N), np.float32); st = np.zeros(6); al = 1 - np.exp(-np.log(2.) / 180); ann = np.sqrt(365. * 6); k = 0.; x1 = np.nan; x2 = np.nan; blk = 0.; on = False; w0 = np.zeros(N); e = np.zeros(N)
    for t in range(T):
        if (t + 1) % 4 == 0:
            if x2 == x2: E2._ewm(st, x2, al)
            x2 = x1; x1 = blk if on else np.nan; blk = 0.; on = False; v = E2._sd(st, 120) * ann; k = min(target / v, 1e3) if v == v and v > 0 else 0.
        if (t + 1) % step == 0:
            act = np.where(ok[t] | (w != 0))[0]; q = 1 / k if k > 0 else 1e9; tot = 0.
            for i in act:
                if not ok[t, i]: w[i] = 0.
            for i in act: w0[i] = w[i]; tot += be[t, i] * w[i]
            for _ in range(sweeps):
                big = 0.
                for i in act:
                    if not ok[t, i]: continue
                    si = sg[t, i]; v = g * (si * si + lam * (be[t, i] * sm[t]) ** 2); h = mu[t, i] - g * lam * be[t, i] * sm[t] ** 2 * (tot - be[t, i] * w[i]); a = (h - kap * cost[t, i]) / v; b = (h + kap * cost[t, i]) / v; x = a if w0[i] < a else (b if w0[i] > b else w0[i]); x = min(max(x, -caps[t, i] * q), capl[t, i] * q); big = max(big, abs(x - w[i]) * si); tot += be[t, i] * (x - w[i]); w[i] = x
                if big < 1e-7: break
        gr = 0.
        for i in range(N): e[i] = min(max(w[i] * k, -caps[t, i]), capl[t, i]); gr += abs(e[i])
        f = min(1., mg / max(gr, 1e-9))
        for i in range(N): E[t, i] = e[i] * f
        for i in range(N):
            if w[i] != 0: blk += w[i] * (r[t, i] - pay[t, i]); on = True; w[i] *= 1 + r[t, i]
    return E
def common(G, U):      # what moves the coins together: their mean 4-hour move (each in its own usual size), its size a day, and each coin's share in it
    z = G["r4"] / np.vstack([np.full((1, G["r4"].shape[1]), np.nan), G["vol"][3::4][:-1]]) * 6 ** .5; z = np.clip(np.where(np.isfinite(z), z, np.nan), -5, 5); m = pd.Series(np.nanmean(np.where(U[3::4], z, np.nan), 1)); x = pd.DataFrame(z); e = lambda y: y.ewm(halflife=180, min_periods=60); c = e(x.mul(m, axis=0)).mean().div(e(m ** 2).mean(), axis=0).clip(0, 3).fillna(1.).values; sd = np.sqrt(e(m ** 2).mean().values); n = G["n"]; up = lambda y: np.vstack([np.repeat(y[:1], 3, 0), np.repeat(y, 4, 0)])[:n]
    return up(c) * np.where(np.isfinite(G["vol"]), G["vol"], 0.), np.nan_to_num(up(sd[:, None])[:, 0], nan=1.)
def trade(G, bk, p, U, share=.5, kap=.7, target=.4, mg=3., small=1., lam=0., cost=None, least=1e7, C=None, step=4, wide=.25, short=.05):      # small: limit of coins under `least` a day, as a share of the usual one
    mu, ok0, v = E2.neutral(G, np.where(U, p, np.nan) * G["vol"]); wish = np.where(ok0, mu / (ST.RISK * v ** 2), 0.); ke = E2.scale(G, wish); want = np.where(ke[:, None] > 0, bk / np.maximum(ke, 1e-9)[:, None], 0.); ok = (ok0 | (np.abs(want) > 0)) & np.isfinite(G["pf"]) & np.isfinite(G["vol"]); vv = np.where(np.isfinite(G["vol"]), G["vol"], 1.); mj = E2.major(G); f = np.where(G["adv"] >= least, 1., small) if small < 1 else np.ones(p.shape); be, sm = C if C is not None else (np.zeros(p.shape), np.zeros(len(p)))
    return whole((1 - share) * np.where(ok0, mu, 0.) + share * ST.RISK * vv ** 2 * want, vv, G["cost"] if cost is None else cost, G["r"], G["pay"], ok, kap * (1 - share), ST.RISK, step, wide * f, np.where(mj, wide, short * f), target, mg, 40 if C is None else 80, be, sm, lam).astype(float)
def f1(d): e = np.cumprod(1 + d.values); m = (1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1; return f"{e[-1] ** (30.4375 / len(e)) - 1:+.1%} (SR {d.mean() / d.std() * 365 ** .5:.2f}, fall {(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min():.0%}, worst month {m.min():+.0%}, vol {d.std() * 365 ** .5:.0%})"
def show(tag, G, W, PAY, step=4, band=.2):
    o = []
    for n, (cb, cs) in PAY.items(): net, c, Q = L.run(G, W, cb, cs, band, step); d = E2.day(G, net, A, B); k = (G["t"] >= A) & (G["t"] < B); o.append((n, d)); y = " ".join(f"{(1 + d[str(q)]).prod() ** (30.4375 / len(d[str(q)])) - 1:+.1%}" for q in (2021, 2022, 2023)) if len(o) == 1 else y; pays = c[k].sum() / np.abs(Q[k]).sum() * 1e4 if len(o) == 1 else pays
    k4 = k & ((np.arange(G["n"]) + 1) % step == 0); w = W[k4]; print(f"{tag:58s} " + " | ".join(f"{n} {f1(d)}" for n, d in o) + f" | {y} | {np.abs(Q[k]).sum() / 914:.2f} a day at {pays:.1f} bps, {(np.abs(w) > 1e-4).sum(1).mean():.0f} coins, gross {np.abs(w).sum(1).mean():.1f}, net {w.sum(1).mean():+.2f}", flush=True); return o[0][1]
def go(G, P, J, step=4):      # the variants side by side, printed in order
    from multiprocessing import get_context
    global _J; _J = lambda i: show(J[i][0], G, J[i][1](), P, step)
    with get_context("fork").Pool(4) as Q: return Q.map(_do, range(len(J)), chunksize=1)
def _do(i): return _J(i)
if __name__ == "__main__":
    G = ST.grid(B); what = sys.argv[1]
    if what == "costs":
        P = costs(G); k = (G["t"] >= A) & (G["t"] < B) & ((np.arange(G["n"]) + 1) % 4 == 0); a = G["adv"][k]; U = G["U"][k]
        for lo, hi in ((3e6, 5e6), (5e6, 1e7), (1e7, 2e7), (2e7, 5e7), (5e7, 2e8), (2e8, 1e13)): q = U & (a >= lo) & (a < hi); print(f"${lo / 1e6:.0f}M to ${hi / 1e6:.0f}M a day: {q.sum() / len(q):.0f} coins; paid a trade, bps: at market {(G['cost'][k][q]).mean() * 1e4:.1f}; " + "; ".join(f"{n}: buying {b[k][q].mean() * 1e4:.1f}, selling {s[k][q].mean() * 1e4:.1f}" for n, (b, s) in P.items()))
    if what == "more":
        bk, P, p1, p2 = ST.book(G), costs(G), first_engine(G), second_engine(G); p = both(p1, p2); us = universe(G, 100, 1e7); C = {n: universe(G, 200, x) for n, x in (("over $5M", 5e6), ("over $3M", 3e6))}
        J = [("the app 0.24.0: 100 over $10M", lambda: ST.second({**G, "U": us}, bk, np.where(us, p, np.nan), .5, .7, False)), ("the same, new code", lambda: trade(G, bk, p, us)), ("  second engine alone", lambda: trade(G, bk, p2, us))] + [(f"{n}, limits x{sm:g} for the small, x{kap:g}", lambda U=U, sm=sm, kap=kap: trade(G, bk, p, U, small=sm, kap=kap)) for n, U in C.items() for sm in (1., .5) for kap in (.7, .4)]; go(G, P, J)
    if what == "hedge":
        bk, P, p1, p2 = ST.book(G), costs(G), first_engine(G), second_engine(G); p = both(p1, p2); us = universe(G, 100, 1e7); J = []
        for n, U in (("the app's 100", us), ("over $5M", universe(G, 200, 5e6)), ("over $3M", universe(G, 200, 3e6))):
            C = common(G, U); J += [(f"{n}, common risk x{lam:g}, gross <= {mg:g}, shorts <= {sh:.0%}", lambda U=U, C=C, lam=lam, mg=mg, sh=sh: trade(G, bk, p, U, lam=lam, C=C if lam else None, mg=mg, short=sh)) for lam, mg, sh in ((0., 3., .05), (.5, 3., .05), (1., 3., .05), (0., 5., .05), (1., 5., .05), (0., 5., .08), (1., 5., .08))]
        go(G, P, J)
