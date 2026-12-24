# fifteenth search: the optimiser with a risk that follows what the book expects to earn for its risk; shorts limited by the number of coins. 2021-07..2024-12 (z33.py). usage: UNI=all z36.py first | ...
import sys, time
import numpy as np, pandas as pd, numba as nb, rounds.z33 as Z, rounds.z16 as Z16, rounds.z1 as Z1, engine2 as E2, limits as L, second_trade as ST
N4 = "qmplace_net0+qmplace_net1+qm24place_net2+qm24place_net3"; T8 = "qm_y8+qn_y8+qm_y12+qn_y12+qm_y24+qm_e24"; MIX = T8 + "+" + N4; FLOOR = 1.5e6
@nb.njit(cache=True)
def joint(mu, want, share, sg, cost, r, pay, ok, C, per, t0, lam, kap, g, step, capl, caps, target, mg, sweeps, a, S0, hs, lo, hi, days, b, first=0.):
    # as z14.joint. a: how strongly the risk follows the expected Sharpe of a day S (S / S0 to the power a, between lo and hi), S averaged with a half-life of hs hours; days: half-life of the book's own past risk; b: part of the risk's measure taken from the correlations now; first: the scale the limits go by until the own past risk is known (0: no limits, as tested; the app's replay of 60 days needs one, z65.py)
    T, N = mu.shape; w = np.zeros(N); E = np.zeros((T, N), np.float32); st = np.zeros(6); al = 1 - np.exp(-np.log(2.) / (6 * days)); ann = np.sqrt(365. * 6); k = 0.; x1 = np.nan; x2 = np.nan; blk = 0.; on = False; w0 = np.zeros(N); e = np.zeros(N); u = np.zeros(N); m = np.zeros(N); K = np.zeros((T, 3)); As = 1 - np.exp(-np.log(2.) / hs); s1 = 0.; s0 = 0.; f = 1.; sm = np.nan; sl = 0.; sn = 0.; k0 = 0.
    for t in range(t0, T):
        if (t + 1) % 4 == 0:
            if x2 == x2: E2._ewm(st, x2, al)
            x2 = x1; x1 = blk if on else np.nan; blk = 0.; on = False; v = E2._sd(st, 120) * ann; k0 = min(target / v, 1e3) if v == v and v > 0 else 0.
        k = k0 * f
        if (t + 1) % step == 0:
            act = np.where(ok[t] | (w != 0))[0]; q = 1 / k if k > 0 else 1 / (first * f) if first > 0 else 1e9; c = C[(t - t0) // per]
            for i in act:
                if not ok[t, i]: w[i] = 0.
            for i in act: w0[i] = w[i]
            for i in act:
                x = w[i] * sg[t, i]; y = want[t, i] * sg[t, i]
                for j in act:
                    if j != i: z = lam * c[i, j] * sg[t, j]; x += z * w[j]; y += z * want[t, j]
                u[i] = x; m[i] = (1 - share) * mu[t, i] + share * g * sg[t, i] * y
            for _ in range(sweeps):
                big = 0.
                for i in act:
                    if not ok[t, i]: continue
                    si = sg[t, i]; v = g * si * si; h = m[i] - g * si * (u[i] - w[i] * si); x1_ = (h - kap * cost[t, i]) / v; x2_ = (h + kap * cost[t, i]) / v; x = x1_ if w0[i] < x1_ else (x2_ if w0[i] > x2_ else w0[i]); x = min(max(x, -caps[t, i] * q), capl[t, i] * q); d = x - w[i]
                    if d != 0.:
                        big = max(big, abs(d) * si); w[i] = x; u[i] += d * si
                        for j in act:
                            if j != i: u[j] += lam * c[i, j] * si * d
                if big < 1e-6: break
            ex = 0.; va = 0.
            for i in act: ex += w[i] * mu[t, i]; va += w[i] * sg[t, i] * (w[i] * sg[t, i] + (u[i] - w[i] * sg[t, i]) / lam)      # with the whole correlations
            if va > 0:
                sd = va ** .5; s1 += As * (ex / sd - s1); s0 += As * (1 - s0); S = s1 / s0
                sl += (1 - np.exp(-np.log(2.) / (24 * days))) * (sd - sl); sn += (1 - np.exp(-np.log(2.) / (24 * days))) * (1 - sn); sm = sd if sm != sm else sm + As * (sd - sm)
                f = min(max((max(S, 0.) / S0) ** a, lo), hi) * (min(max((sl / sn) / sm, .3), 3.) ** b if b > 0 else 1.); K[t, 0] = S; K[t, 1] = sd; K[t, 2] = f
            k = k0 * f
        gr = 0.
        for i in range(N): e[i] = min(max(w[i] * k, -caps[t, i]), capl[t, i]); gr += abs(e[i])
        h = min(1., mg / max(gr, 1e-9))
        for i in range(N): E[t, i] = e[i] * h
        for i in range(N):
            if w[i] != 0: blk += w[i] * (r[t, i] - pay[t, i]); on = True; w[i] *= 1 + r[t, i]
    return E, K
def trade(X, p, share=.35, kap=1.4, target=.4, mg=5., wide=.25, short=.05, by=.5, least=FLOOR, top=400, lam=.7, a=0., S0=.65, hs=24., lo=.4, hi=2., days=30., b=0., full=False, risk=None, bk=None, hard=None, chance=None, jp=0., jlo=.3, jhi=2., size=None, sp=1., first=0.):      # by: shorts to short x (100 / number of coins)^by
    G = X["G"]; bk = X["bk"] if bk is None else bk; g = risk or ST.RISK; U = Z1.universe(G, top, least); mu, ok0, v = E2.neutral(G, np.where(U, p, np.nan) * G["vol"]); m4 = ((np.arange(G["n"]) + 1) % 4 == 0)[:, None]; wish = np.where(ok0 & m4, mu / (g * v ** 2), 0.); ke = E2.scale(G, wish); want = np.where(ke[:, None] > 0, bk / np.maximum(ke, 1e-9)[:, None], 0.); ok = (ok0 | (np.abs(want) > 0)) & np.isfinite(G["pf"]) & np.isfinite(G["vol"]); vv = np.where(np.isfinite(G["vol"]), G["vol"], 1.); mj = E2.major(G); n = np.maximum(U.sum(1), 1); sh = (short * (100 / n) ** by)[:, None] * np.ones(p.shape); sh = sh if chance is None or not jp else sh * np.where(np.isfinite(chance), np.clip((.003 / np.maximum(chance, 1e-5)) ** jp, jlo, jhi), 1.)      # chance: that the coin jumps up in the next 24 hours; its usual value .003
    if size is not None: vv = vv * np.where(np.isfinite(size), np.clip(size, .4, 3.) ** sp, 1.)      # size: how far it will move against its usual move
    C, t0 = X["M"]
    E, K = joint(np.where(ok0, mu, 0.), want, share, vv, G["cost"] if hard is None else G["cost"] * hard, G["r"], G["pay"], ok, C, 24, t0, lam, kap * (1 - share), g, 1, wide * np.ones(p.shape), np.where(mj, wide, sh), target, mg, 60, a, S0, hs, lo, hi, days, b, first); return (E.astype(float), K) if full else E.astype(float)
def fair(d, deep=.05, tail=.05):      # a month's profit if the bets were scaled so that the 5% worst days of the way down lie 5% under the last peak on average: less a matter of one day than the worst fall
    x = d.values
    def cd(k): e = np.cumprod(1 + k * x); u = e / np.maximum.accumulate(np.r_[1, e])[1:] - 1; m = max(1, int(tail * len(u))); return -np.sort(u)[:m].mean()
    lo, hi = .01, 20.
    for _ in range(50): k = (lo + hi) / 2; lo, hi = (k, hi) if cd(k) < deep else (lo, k)
    return np.prod(1 + lo * x) ** (30.4375 / len(x)) - 1
def show(tag, R, two=True):
    o = []
    for n in list(R[0])[:2 if two else 1]: d = [r[n][0] for r in R]; o.append((f"{n}: " if two else "") + " | ".join("%s %+.1f%% %.2f %.0f%% %+.0f%% fair %.1f%%" % (y, *(v * s for v, s in zip(Z.stats(x), (100, 1, 100, 100))), fair(x) * 100) for y, x in (("21-23", d[0]), ("2024", d[1]), ("ALL", pd.concat(d)))))
    q = [np.abs(r["limit"][2]).sum() / len(r["limit"][0]) for r in R]; print(f"{tag[:64]:64s} " + " || ".join(o) + f" || {q[0]:.1f}, {q[1]:.1f}", flush=True)
F = {}
def start(mix=MIX):
    for k in (1, 2):
        if k not in Z._X: Z._X[k] = Z.load(k)
        F[k] = {}
    add(mix)
def add(*mix):
    for m in mix:
        for k in (1, 2): F[k][m] = Z.forecast(Z._X[k], m)
_J = []
def _do(i): tag, k, m = _J[i]; return tag, [Z.judge(X, trade(X, F[q][m], **k)) for q, X in Z._X.items()]
def go(J, procs=3, two=True):      # J: [(name, settings[, mix])]
    from multiprocessing import get_context
    _J[:] = [(j[0], j[1], j[2] if len(j) > 2 else MIX) for j in J]
    with get_context("fork").Pool(procs) as Q: [show(*r, two=two) for r in Q.imap(_do, range(len(J)))]
if __name__ == "__main__":
    t = time.time(); start()
    if sys.argv[1] == "first": go([("the risk as now, shorts 5%", dict(by=0.)), ("shorts 5% x root(100 / coins)", {})] + [(f"risk x (S / {S0:g})^{a:g}, {hs:g} h, to {hi:g}, gross to {mg:g}", dict(a=a, S0=S0, hs=hs, hi=hi, mg=mg)) for a, S0, hs, hi, mg in ((.5, .65, 24, 2, 5), (1, .65, 24, 2, 5), (1.5, .65, 24, 2, 5), (2, .65, 24, 2, 5), (1, .65, 6, 2, 5), (1, .65, 72, 2, 5), (1, .65, 24, 1.5, 5), (1, .65, 24, 3, 5), (1, .65, 24, 2, 7), (0, .65, 24, 2, 7), (1, .8, 24, 2, 5), (1, .5, 24, 2, 5))], two=False)
    if sys.argv[1] == "own": go([(f"own past risk over {d:g} days, b {b:g}, a {a:g}", dict(days=d, b=b, a=a)) for d, b, a in ((15, 0, 0), (60, 0, 0), (120, 0, 0), (30, .5, 0), (30, 1, 0), (30, .5, 1), (60, 0, 1), (120, 0, 1), (120, .5, 1))], two=False)
    print(round(time.time() - t), "s")
