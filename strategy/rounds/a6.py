# sixteenth search: decisions several times an hour. The same optimiser and the same simulation as the hourly ones (a3.py, z33.py) on a grid of M steps an hour: prices, limit orders and their costs from the minutes, forecasts between the full hours from a5.py.
# usage (M: steps an hour, or 2:45 for a second step at quarter to): UNI=all a6.py make M (prices and costs at the steps between the hours -> data/a6_K_M.npz) | check M | every M ...
import sys, time, os
import numpy as np, pandas as pd, numba as nb, limits as L, engine2 as E2, second_trade as ST, rounds.z33 as Z, rounds.z36 as Y, rounds.z1 as Z1, rounds.a1 as A, rounds.a3 as A3
D = Z.D; RULES = {"limit": (0., 1, 15, 0.), "2 bps through": (0., 1, 15, 2e-4)}; FIRST = 2
def _one(a):      # one coin's month: price at each step (two minutes after it), what buying and selling costs there
    k, s, i, m, marks, first, last = a; z = A.minutes(s, m)
    if z is None: return None
    x, tick = z; c = pd.Series(x[:, 2]).ffill(limit=120).values.astype(float); t0, a0, b0, slip = _S[k]; H = len(x) // 60; t = int((pd.Timestamp(m + "-01") - t0).total_seconds() // 3600) + np.arange(H); w = (t >= a0) & (t < b0); t, j = t[w], np.arange(H)[w] * 60
    if not len(t): return None
    pf = np.full((len(t), len(marks)), np.nan); C = np.full((len(RULES), 2, len(t), len(marks)), np.nan); pad = np.vstack([x, np.full((60, 3), np.nan, x.dtype)]); cc = np.r_[c, np.full(60, np.nan)]
    for q, mk in enumerate(marks):
        ref = cc[j + mk + FIRST - 1]; p0 = np.where(j + mk + first > 0, cc[j + mk + first - 1], np.nan); pf[:, q] = ref; ok = np.isfinite(ref) & np.isfinite(p0); W = np.stack([pad[b:b + first + last] for b in j[ok] + mk]).astype(np.float32) if ok.any() else None
        if W is None: continue
        for r, (off, every, _, th) in enumerate(RULES.values()):
            for u, sd in enumerate((1., -1.)): f, lim, _ = L.fill(W, p0[ok], np.full(ok.sum(), tick), np.full(ok.sum(), sd), off, every, last, th, first); C[r, u, ok, q] = f + sd * (p0[ok] / ref[ok] - 1) + np.where(lim, L.MAKER, L.TAKER + slip[t[ok], i])
    return i, t, pf.astype(np.float32), C.astype(np.float32)
def make(marks, first=FIRST, last=15, procs=4, stretches=(1, 2)):      # -> {stretch: (pf [hour, step, coin], cost [rule, side, hour, step, coin])}
    from multiprocessing import get_context
    global _S; _S = {}; J = []; O = {}
    for k in stretches:
        X = Z._X.get(k) or Z.load(k); G = X["G"]; a0, b0 = (int(np.searchsorted(G["t"], pd.Timestamp(X[q]))) for q in "AB"); b0 = min(b0, G["n"]); _S[k] = (pd.Timestamp(G["t"][0]), a0, b0, (G["cost"] - L.TAKER).astype(np.float32)); O[k] = (np.full((G["n"], len(marks), len(G["syms"])), np.nan, np.float32), np.full((len(RULES), 2, G["n"], len(marks), len(G["syms"])), np.nan, np.float32)); J += [(k, s, i, str(m), marks, first, last) for m in pd.period_range(X["A"], pd.Timestamp(X["B"]) - pd.Timedelta(days=1), freq="M") for i, s in enumerate(G["syms"])]; del X, G
    with get_context("fork").Pool(procs) as P:
        for (k, *_), r in zip(J, P.imap(_one, J, chunksize=20)):
            if r is not None: i, t, pf, C = r; O[k][0][t, :, i] = pf; O[k][1][:, :, t, :, i] = np.moveaxis(C, 2, 0)
    return O
MARKS = {}      # M -> minutes of the steps between the hours, where they are not evenly spread
def between(M): return MARKS.get(M) or [60 * q // M for q in range(1, M)]
def name(k, M): return f"{D}/a6_{k}_{M}" + ("" if M not in MARKS else "_" + "_".join(map(str, MARKS[M]))) + ".npz"
def ahead(X, M, end):      # the forecasts between the hours: [hour, step 1..M-1, coin]
    G = X["G"]; o = np.full((G["n"], M - 1, len(G["syms"])), np.nan); at = {s: i for i, s in enumerate(G["syms"])}
    for q, mk in enumerate(between(M)):
        for m in pd.period_range(X["A"], pd.Timestamp(X["B"]) - pd.Timedelta(days=1), freq="M"):
            f = f"{D}/a5/{end}_{mk:02d}_{m}.npz"
            if not os.path.exists(f): print("missing", f); continue
            z = np.load(f, allow_pickle=True); j = np.array([at.get(s, -1) for s in z["syms"]]); r = int(z["first"]) - X["lo"] + np.arange(len(z["p"])); w = (r >= 0) & (r < G["n"]); o[np.ix_(r[w], [q], np.where(np.isin(np.arange(len(at)), j))[0])] = z["p"][w][:, np.argsort(j)[(j < 0).sum():]][:, None]
    return o
def grid(k, M, cut=None):      # a stretch on M steps an hour
    X = Z._X.get(k) or Z.load(k); G = X["G"]; n, N = G["U"].shape; z = np.load(name(k, M)); pf1 = np.where(np.isfinite(z["pf"]), z["pf"], G["pf"][:, None]); pf = np.concatenate([G["pf"][:, None], pf1], 1); r = np.empty((n, M, N)); r[:, :-1] = np.nan_to_num(pf[:, 1:] / pf[:, :-1] - 1); r[:, -1] = np.nan_to_num((1 + G["r"]) * np.where(np.isfinite(pf[:, 0] / pf[:, -1]), pf[:, 0] / pf[:, -1], 1.) - 1); pay = np.zeros((n, M, N)); pay[:, -1] = G["pay"]; up = lambda x: np.repeat(x, M, 0); fl = lambda x: x.reshape(n * M, N)
    P = {}
    for ri, (nm, (cb, cs)) in enumerate(X["P"].items()): P[nm] = tuple(fl(np.concatenate([c0[:, None], np.where(np.isfinite(z["cost"][ri, u]), z["cost"][ri, u], G["cost"][:, None])], 1)) for u, c0 in enumerate((cb, cs)))
    t = (pd.DatetimeIndex(np.repeat(G["t"], M)) + pd.to_timedelta(np.tile([0] + between(M), n), "min")); return dict(X=X, M=M, P=P, A=X["A"], B=X["B"], G=dict(n=n * M, t=t, syms=G["syms"], btc=G["btc"], eth=G["eth"], r=fl(r), pay=fl(pay), pf=fl(pf), vol=up(G["vol"]), beta=up(G["beta"]), cost=up(G["cost"]), adv=up(G["adv"]), U=up(G["U"])))
@nb.njit(cache=True)
def joint(mu, want, share, sg, cost, r, pay, ok, C, per, t0, lam, kap, g, capl, caps, target, mg, sweeps, a, S0, hs, lo, hi, days, eta, top, M, go):      # a3.joint with M steps an hour; go[t]: may it trade at this step
    T, N = mu.shape; w = np.zeros(N); E = np.zeros((T, N), np.float32); st = np.zeros(6); al = 1 - np.exp(-np.log(2.) / (6 * days)); ann = np.sqrt(365. * 6); x1 = np.nan; x2 = np.nan; blk = 0.; on = False; w0 = np.zeros(N); e = np.zeros(N); u = np.zeros(N); m = np.zeros(N); K = np.zeros((T, 5)); As = 1 - np.exp(-np.log(2.) / (hs * M)); s1 = 0.; s0 = 0.; f = 1.; k0 = 0.; price = 0.; usual = 0.; h = 1.
    for t in range(t0, T):
        if t % M == 0 and (t // M + 1) % 4 == 0:
            if x2 == x2: E2._ewm(st, x2, al)
            x2 = x1; x1 = blk if on else np.nan; blk = 0.; on = False; v = E2._sd(st, 120) * ann; k0 = min(target / v, 1e3) if v == v and v > 0 else 0.
        k = k0 * f; act = np.where(ok[t] | (w != 0))[0]; q = 1 / k if k > 0 else 1e9; c = C[(t - t0) // per]; tot = 0.; cnt = 0
        if go[t]:
            for i in act:
                if not ok[t, i]: w[i] = 0.
                elif mu[t, i] != 0.: tot += abs(mu[t, i]); cnt += 1
            if cnt: usual = tot / cnt if usual == 0. else usual + .01 / M * (tot / cnt - usual)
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
                    si = sg[t, i]; v = g * si * si; hh = m[i] - g * si * (u[i] - w[i] * si); x = A3.best(hh, v, kap * cost[t, i], l, w0[i]); x = min(max(x, -caps[t, i] * q), capl[t, i] * q); d = x - w[i]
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
        if k > 0: price = min(max(price + eta / M * (gr / mg - 1), 0.), top)
        K[t, 3] = price; K[t, 4] = gr; h = min(1., mg / max(gr, 1e-9))
        for i in range(N): E[t, i] = e[i] * h
        for i in range(N):
            if w[i] != 0: blk += w[i] * (r[t, i] - pay[t, i]); on = True; w[i] *= 1 + r[t, i]
    return E, K
def trade(V, p, eta=0., top_=2., full=False, own=None, go=None, **k):      # V: grid(), p: [hour, step, coin]; go: at which steps of the hour it may trade
    X, M, G = V["X"], V["M"], V["G"]; n, N = X["G"]["U"].shape; q = A3.ready(X, p[:, 0], **k); up = lambda x: np.repeat(x, M, 0); g = X["G"]; U = Z1.universe(g, k.get("top", 400), k.get("least", 1.5e6)); mu = np.empty((n, M, N)); mu[:, 0] = q["mu"]
    for j in range(1, M): m, o, _ = E2.neutral({**g, "pf": G["pf"][j::M]}, np.where(U, p[:, j], np.nan) * g["vol"]); mu[:, j] = np.where(o, m, 0.)
    a = np.ones(n * M, bool) if go is None else np.tile(np.asarray(go, bool), n); E, K = joint(mu.reshape(n * M, N), up(q["want"]), q["share"], up(q["sg"]), up(q["cost"]), G["r"], G["pay"], up(q["ok"]), q["C"], 24 * M, q["t0"] * M, q["lam"], q["kap"], q["g"], up(q["capl"]), up(q["caps"]), q["target"], q["mg"], q["sweeps"], q["a"], q["S0"], q["hs"], q["lo"], q["hi"], q["days"], eta, top_, M, a); return (E, K) if full else E
def judge(V, W, band=.2, go=None): return {n: (E2.day(V["G"], (r := _run(np.nan_to_num(W).astype(float), V["G"]["r"], V["G"]["pay"], *c, band, np.ones(len(W), bool) if go is None else np.tile(np.asarray(go, bool), len(W) // len(go))))[0], V["A"], V["B"]), r[1], r[2]) for n, c in V["P"].items()}
_run = L._run
def _do(j):
    k, i = j; tag, f, kw = _J[i]; V = _V[k]; W, K = trade(V, f(V, _P[k]), full=True, **kw); R = judge(V, W, go=kw.get("go")); a, b = (int(np.searchsorted(V["G"]["t"], pd.Timestamp(V[z]))) for z in "AB"); return i, k, R, f"held {np.abs(W[a:b]).sum(1).mean():.2f}, wished {np.nanmean(K[a:b, 4]):.1f}, price {K[a:b, 3].mean():.2f}, vol {R['limit'][0].std() * 365 ** .5:.0%}"
_J, _V, _P = [], {}, {}
def go(J, M, procs=3):      # J: [(name, forecasts from (V, {"p": hourly, "q": between}), settings)]
    from multiprocessing import get_context
    _J[:] = J
    for k in (1, 2):
        if k not in _V or _V[k]["M"] != M: _V[k] = grid(k, M); p = np.load(f"{D}/a1_{k}.npz")["p"].astype(float); _P[k] = np.concatenate([p[:, None], ahead(_V[k]["X"], M, _V[k]["X"]["end"])], 1).astype(np.float32)
    H = {}
    with get_context("fork").Pool(procs) as Q:
        for i, k, R, s in Q.imap(_do, [(k, i) for i in range(len(J)) for k in (1, 2)]):
            H.setdefault(i, {})[k] = (R, s)
            if len(H[i]) == 2: Y.show(J[i][0], [H[i][1][0], H[i][2][0]]); print("      " + H[i][1][1] + " | " + H[i][2][1], flush=True)
if __name__ == "__main__":
    t = time.time(); what, M = sys.argv[1], int(sys.argv[2].split(":")[0]); MARKS.update({M: [int(x) for x in sys.argv[2].split(":")[1].split(",")]} if ":" in sys.argv[2] else {})
    if what == "make":
        for k, (pf, C) in make(between(M)).items(): np.savez(name(k, M), pf=pf, cost=C); print(k, pf.shape, "prices at", between(M), np.isfinite(pf).mean((0, 2)).round(3), round(time.time() - t), "s", flush=True)
    if what == "zero":      # the same at the full hours: must be what the hourly simulation uses
        O = make([0], stretches=(2,)); X = Z.load(2); G = X["G"]; pf, C = O[2]; U = G["U"]; a = int(np.searchsorted(G["t"], pd.Timestamp(X["A"]))); s = slice(a, G["n"]); d = np.abs(pf[s, 0] / G["pf"][s] - 1)[U[s]]; print("price", np.nanmax(d), np.isnan(d).mean())
        for r, (nm, c) in enumerate(X["P"].items()):
            for u in (0, 1): e = np.abs(C[r, u, s, 0] - c[u][s])[U[s]]; print(nm, "buy" if u == 0 else "sell", "largest difference", np.nanmax(e), "share over 0.01 bps", np.nanmean(e > 1e-6), "missing", np.isnan(e).mean())
    hour = lambda V, p: np.concatenate([p[:, :1]] * V["M"], 1); now = lambda V, p: p; prev = lambda p: np.concatenate([np.full((1, p.shape[2]), np.nan, p.dtype), p.reshape(-1, p.shape[2])[:-1]]).reshape(p.shape); mix = lambda w: lambda V, p: np.where(np.isfinite(prev(p)), (1 - w) * p + w * prev(p), p)
    if what == "every": go([("decided at the full hours", hour, dict(go=[True] + [False] * (M - 1))), ("decided at every step", now, {}), ("every step, hurdle 1.8", now, dict(kap=1.8)), ("every step, a quarter of the forecast before", mix(.25), {}), ("full hours, price 2% an hour", hour, dict(go=[True] + [False] * (M - 1), eta=.02)), ("every step, price 2% an hour", now, dict(eta=.02))], M)
    print(round(time.time() - t), "s")
