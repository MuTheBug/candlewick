# fifteenth search: patient orders. As now a limit order waits 15 minutes, then the rest is bought at market. Here it waits longer and is left alone if nothing comes: the next hour decides again.
# usage: UNI=all z50.py rules | hurdle ...   (z33_1.pkl, z33_2.pkl)
import sys, time
import numpy as np, pandas as pd, numba as nb, limits as L, engine2 as E2, rounds.z33 as Z, rounds.z36 as Y
B = "qm_y8+qn_y8+qm_y12+qn_y12+4*n:y8,y12,y24~1*qj_x24"; A = dict(a=1., share=.2)
@nb.njit(cache=True)
def _patient(W, r, pay, cb, cs, band):      # as limits._run; where the order is not done (NaN) the position stays
    T, N = W.shape; cur = np.zeros(N); net = np.zeros(T); Q = np.zeros((T, N), np.float32); paid = np.zeros(T); miss = 0.
    for t in range(T):
        g = 0.; k = 0.
        for i in range(N):
            x = W[t, i]; n = cur[i]
            if abs(x - n) > band * max(abs(x), 1e-9) or x == 0 or (x > 0) != (n > 0): n = x
            q = n - cur[i]
            if q != 0.:
                c = cb[t, i] if q > 0 else cs[t, i]
                if c == c: Q[t, i] = q; k += abs(q) * c
                else: miss += abs(q); n = cur[i]
            g += n * (r[t, i] - pay[t, i]); cur[i] = n
        net[t] = g - k; paid[t] = k; e = max(1 + net[t], .05)
        for i in range(N): cur[i] *= (1 + r[t, i]) / e
    return net, paid, Q, miss
def fills(X, rules, a=None, b=None, first=2):      # rules: (off, every, last, through, market at the end?); first: minutes from the hour's end to the order -> [(buying, selling)]: cost against the price of minute 2, NaN = not done
    G = X["G"]; a, b = pd.Timestamp(a or X["A"]), pd.Timestamp(b or X["B"]); lo, hi = np.searchsorted(G["t"], a), np.searchsorted(G["t"], b); O = [tuple(np.full(G["pf"].shape, np.nan, np.float32) for _ in "bs") for _ in rules]
    for m in pd.period_range(a, b - pd.Timedelta(days=1), freq="M"):
        h0 = int((m.start_time - G["t"][0]).total_seconds() // 3600)
        for i, s in enumerate(G["syms"]):
            try: z = np.load(f"{L.HOME}/lim/{s}_{m}.npz")
            except FileNotFoundError: continue
            x = z["x"]; tick = float(z["tick"]); any_ = np.isfinite(x[:, :, 2]).any(1)
            for h in range(4):
                t = h0 + 4 * np.arange(len(x)) + h; k = (t >= lo) & (t < min(hi, G["n"])) & any_; k[k] = np.isfinite(G["pf"][t[k], i]); t = t[k]
                if not len(t): continue
                y = x[k]; p2 = G["pf"][t, i].astype(float); p0 = p2 if first == 2 else np.where(np.isfinite(y[:, 60 * h + first - 1, 2]), y[:, 60 * h + first - 1, 2], p2).astype(float); ref = p0 / p2 - 1; tk = np.full(len(t), tick); mk = G["cost"][t, i]
                for (off, every, last, th, market), O_ in zip(rules, O):
                    for side, o in zip((1., -1.), O_): c, lim, _ = L.fill(y, p0, tk, np.full(len(t), side), off, every, last, th, 60 * h + first); o[t, i] = np.where(lim, c + side * ref + L.MAKER, c + side * ref + mk if market else np.nan)
    return O
def judge(X, W, O, band=.2): G = X["G"]; r = _patient(np.nan_to_num(W), G["r"], G["pay"], *(o.astype(np.float64) for o in O), band); return E2.day(G, r[0], X["A"], X["B"]), r[1], r[2], r[3]
def line(tag, R):
    o = [" | ".join("%s %+.1f%% %.2f %.0f%%" % (y, *(v * s for v, s in zip(Z.stats(x[0]), (100, 1, 100)))) for y, x in zip(("21-23", "2024"), r)) for r in R]; q = [(np.abs(r[2]).sum(), r[1].sum(), r[3], len(r[0])) for r in R[0]]
    print(f"{tag:46s} " + " || through ".join(o) + " || " + " | ".join(f"{a / n:.1f} a day at {c / a * 1e4:+.1f} bps, not done {m / (m + a):.0%}" for a, c, m, n in q), flush=True)
_W = {}
def _one(j):      # one rule on both stretches: j = (tag, off, every, last, market[, first])
    tag, off, every, last, mk = j[:5]; R = [[], []]; first = j[5] if len(j) > 5 else 2
    for k, X in Z._X.items():
        for q, O in enumerate(fills(X, [(off, every, last, 0., mk), (off, every, last, 2e-4, mk)], first=first)): R[q].append(judge(X, _W[k], O))
    return tag, R
def go(J, procs=2):
    from multiprocessing import get_context
    with get_context("fork").Pool(procs) as Q: [line(*r) for r in Q.imap(_one, J)]
if __name__ == "__main__":
    t = time.time(); Y.start(B)
    if sys.argv[1] == "rules":
        for k, X in Z._X.items(): _W[k] = Y.trade(X, Y.F[k][B], **A)
        go([("now: 15 minutes, then market", 0., 1, 15, True), ("58 minutes, then market", 0., 1, 58, True), ("15 minutes, else nothing", 0., 1, 15, False), ("58 minutes, else nothing", 0., 1, 58, False), ("58 min, moved every 5, else nothing", 0., 5, 58, False), ("58 min, never moved, else nothing", 0., 99, 58, False), ("58 min, 5 bps away, else nothing", 5e-4, 1, 58, False), ("58 min, 5 bps away, every 5, else nothing", 5e-4, 5, 58, False), ("58 min, 10 bps away, every 5, else nothing", 1e-3, 5, 58, False)])
    if sys.argv[1] == "late":
        for k, X in Z._X.items(): _W[k] = Y.trade(X, Y.F[k][B], **A)
        go([(f"order {f} minutes after the hour", 0., 1, 15, True, f) for f in (1, 2, 3, 5, 10, 20)])
    print(round(time.time() - t), "s")
