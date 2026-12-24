# fourteenth search: deciding every hour or every two hours, with forecasts made anew each time. usage: UNI=all z16.py costs | z16.py often NAME[+NAME ...]      (needs z10ah<1..3>_<END>_<NAME>.npy from "PHASE=1 z10.py apply")
import os, sys; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, limits as L, engine2 as E2, second_trade as ST, rounds.z1 as Z1, rounds.z11 as Z11, rounds.z14 as Z14
from rounds.z1 import A, B, D
RULES = [(0., 1, 15, 0.), (0., 1, 15, 2e-4)]; F = f"{D}/z16_costs.npz"
def _one(a): lo, hi = a; G = _G; return [(b[k].astype(np.float32), s[k].astype(np.float32)) for k in [(G["t"] >= lo) & (G["t"] < hi)] for b, s in L.matrix(G, lo, hi, RULES, hours=(0, 1, 2, 3))]
def part(G, a, b, rules, hours=(0, 1, 2, 3), first=2):      # as limits.matrix, but only the rows from a to b: [(buying, selling), ...], one pair for each rule; first: minutes from the decision to the order
    lo, hi = np.searchsorted(G["t"], pd.Timestamp(a)), np.searchsorted(G["t"], pd.Timestamp(b)); mk = (L.TAKER + G["slip"][lo:hi].astype(float)).astype(np.float32); O = [(mk.copy(), mk.copy()) for _ in rules]
    for m in [str(p) for p in pd.period_range(a, pd.Timestamp(b) - pd.Timedelta(days=1), freq="M")]:
        h0 = int((pd.Timestamp(m + "-01") - E2.T0).total_seconds() // 3600) - 1
        for i, s in enumerate(G["syms"]):
            f = f"{L.HOME}/lim/{s}_{m}.npz"
            if not os.path.exists(f): continue
            z = np.load(f); X = z["x"]; tick = float(z["tick"]); any_ = np.isfinite(X[:, :, 2]).any(1)
            for h in hours:
                t = h0 + 4 * np.arange(len(X)) + h; k = (t >= lo) & (t < min(hi, G["n"])) & any_; k[k] = np.isfinite(G["pf"][t[k], i]); t = t[k]
                if not len(t): continue
                x = X[k]; p2 = G["pf"][t, i]; p0 = p2 if first == 2 else np.where(np.isfinite(x[:, 60 * h + first - 1, 2]), x[:, 60 * h + first - 1, 2], p2).astype(float); ref = p0 / p2 - 1; tk = np.full(len(t), tick); sl = G["slip"][t, i]
                for (off, every, last, th), (cb, cs) in zip(rules, O):
                    for s_, c_ in ((1., cb), (-1., cs)): c, lim, _ = L.fill(x, p0, tk, np.full(len(t), s_), off, every, last, th, 60 * h + first); c_[t - lo, i] = c + s_ * ref + np.where(lim, L.MAKER, L.TAKER + sl)
    return O
def _some(a): return part(_G, *a, _R)
def _late(a): return part(_G, *a[:2], RULES, first=a[2])
def _go(a): return _one(a)
def costs(G):      # what buying and selling costs at every hour
    global _G; _G = G
    if not os.path.exists(F):
        from multiprocessing import get_context
        d = [str(x.date()) for x in pd.date_range(A, B, freq="3MS")]; J = list(zip(d, d[1:])); mk = (L.TAKER + G["slip"].astype(float)).astype(np.float32); O = {f"{q}{i}": mk.copy() for i in (1, 2) for q in "bs"}
        with get_context("fork").Pool(2) as P: R = P.map(_one, J, chunksize=1)
        for (lo, hi), r in zip(J, R):
            k = (G["t"] >= lo) & (G["t"] < hi)
            for i, (b, s) in enumerate(r): O[f"b{i + 1}"][k] = b; O[f"s{i + 1}"][k] = s
        np.savez(F, **O)
    z = np.load(F); return {"limit": (z["b1"].astype(float), z["s1"].astype(float)), "2 bps through": (z["b2"].astype(float), z["s2"].astype(float))}
def forecasts(G, names, phases=(0, 1, 2, 3)):      # [hour, coin], from the tables of each phase
    o = np.full(G["U"].shape, np.nan)
    for h in phases:
        H = f"h{h}" if h else ""; f = [f"{D}/z10a{H}_{B}_{n}.npy" for n in names]
        if not all(os.path.exists(x) for x in f): print("phase", h, "missing"); continue
        z = np.load(f"{D}/s2a{H}_{B}_rows.npz", allow_pickle=True); p = E2.onto(G, {k: z[k] for k in ("ti", "ci", "syms")}, np.mean([np.load(x) for x in f], 0)); o = np.where(np.isfinite(p), p, o)
    return o
def trade(G, bk, p, U, C, t0, lam, step=4, share=.35, kap=.7, target=.4, mg=5., wide=.25, short=.05, cost=None):      # as z14.trade, decided every `step` hours; the daily book's part measured on the 4-hour marks as before
    mu, ok0, v = E2.neutral(G, np.where(U, p, np.nan) * G["vol"]); m4 = ((np.arange(G["n"]) + 1) % 4 == 0)[:, None]; wish = np.where(ok0 & m4, mu / (ST.RISK * v ** 2), 0.); ke = E2.scale(G, wish); want = np.where(ke[:, None] > 0, bk / np.maximum(ke, 1e-9)[:, None], 0.); ok = (ok0 | (np.abs(want) > 0)) & np.isfinite(G["pf"]) & np.isfinite(G["vol"]); vv = np.where(np.isfinite(G["vol"]), G["vol"], 1.); mj = E2.major(G); f = np.ones(p.shape)
    return Z14.joint(np.where(ok0, mu, 0.), want, share, vv, G["cost"] if cost is None else cost, G["r"], G["pay"], ok, C, 24, t0, lam, kap * (1 - share), ST.RISK, step, wide * f, np.where(mj, wide, short * f), target, mg, 60).astype(float)
def hourly(G, days=10., s=.4, start="2021-01-01", low=.05, warm=120):      # as z14.matrices, from the hourly moves: one matrix a day, known at 00:00
    import second as S2
    lc = np.log(pd.DataFrame(G["c"]).ffill(limit=3).values); r1 = np.where(G["live"], np.diff(lc, axis=0, prepend=np.nan), np.nan); v = np.vstack([np.full((1, r1.shape[1]), np.nan), G["vol"][:-1]]) * 24 ** -.5; live = np.isfinite(r1) & np.isfinite(v); z = np.where(live, np.clip(r1 / v, -5, 5), 0.); N = z.shape[1]; S, W = np.zeros((N, N)), np.zeros((N, N)); t0 = start if isinstance(start, (int, np.integer)) else int(np.searchsorted(G["t"], pd.Timestamp(start))); q = max(0, t0 - 24 * warm); D_ = range(t0, G["n"], 24); out = np.zeros((len(D_), N, N), np.float32); a = .5 ** (1 / (24 * days))
    for d, t in enumerate(D_):
        while q <= t: S2.add(S, W, z[q], live[q], a); q += 1
        act = np.where(G["U"][t:t + 24].any(0))[0]
        if len(act) > 4: out[d][np.ix_(act, act)] = E2.mend(S2.shape(S, W, act, s), low)
    return out, t0
if __name__ == "__main__":
    import time; t = time.time(); G = ST.grid(B); P = costs(G); print("costs", round(time.time() - t), "s", {n: [round(float(np.nanmean(np.where(G["U"][k], b[k], np.nan)) * 1e4), 2) for h in range(4) for k in [(G["t"] >= A) & ((np.arange(G["n"]) + 1) % 4 == h)]] for n, (b, s) in P.items()}, flush=True)
    if sys.argv[1] == "often":
        bk = ST.book(G); nm = sys.argv[2].split("+"); p = forecasts(G, nm); U = Z1.universe(G, 400, 3e6); M = Z14.matrices(G, "2021-01-01", low=.05); have = [np.isfinite(p[(G["t"] >= A) & ((np.arange(G["n"]) + 1) % 4 == h)]).any() for h in range(4)]; print("hours after the mark with forecasts:", have)
        def calm(p, m):      # the mean of the last m hours' forecasts, where there are any
            x = np.where(np.isfinite(p), p, 0.); g = np.isfinite(p).astype(float); a, c = x.copy(), g.copy()
            for j in range(1, m): a[j:] += x[:-j]; c[j:] += g[:-j]
            return np.where(np.isfinite(p), a / np.maximum(c, 1), np.nan)
        kinds = [tuple(float(y) for y in x.split(",")) for x in sys.argv[3:]] or [(4, .7, 1), (2, 1., 1), (1, 1., 1), (1, 1.4, 1), (1, 2., 1), (1, .7, 3), (1, 1., 3), (1, 1.4, 3)]      # step, hurdle, hours averaged
        for s in dict.fromkeys(k[0] for k in kinds): Z1.go(G, P, [(f"every {s:g} h, hurdle {k:g}, mean of {m:g} hours", lambda s=s, k=k, m=m: trade(G, bk, calm(p, int(m)), U, *M, .7, step=int(s), kap=k)) for s_, k, m in kinds if s_ == s], step=int(s))
    if sys.argv[1] == "sets":      # z16.py sets SET SET ...: every hour, hurdle 1.4
        bk = ST.book(G); U = Z1.universe(G, 400, 3e6); M = hourly(G, 5.); Z1.go(G, P, [(f"every hour: {a[:60]}", lambda a=a: trade(G, bk, forecasts(G, a.split("+")), U, *M, .7, step=1, kap=1.4)) for a in sys.argv[2:]], step=1)
    if sys.argv[1] == "keep":      # z16.py keep SET NAME: the positions of one set, for the checks below
        bk = ST.book(G); U = Z1.universe(G, 400, 3e6); M = Z14.matrices(G, "2021-01-01", low=.05); W = trade(G, bk, forecasts(G, sys.argv[2].split("+")), U, *M, .7, step=1, kap=1.4); np.save(f"{D}/z16_{sys.argv[3]}.npy", W.astype(np.float32))
    if sys.argv[1] == "fills":      # z16.py fills NAME: other ways to place the orders, all with decisions every hour. off, minutes between moves, minutes until the rest goes at market, how far through
        W = np.load(f"{D}/z16_{sys.argv[2]}.npy").astype(float); R = [(o, e, l, th) for o, e, l in ((0., 1, 15), (0., 1, 30), (0., 1, 55), (0., 5, 30), (0., 15, 55), (2e-4, 5, 30), (5e-4, 5, 55), (1e-3, 15, 55)) for th in (0., 2e-4)]
        from multiprocessing import get_context
        d = [str(x.date()) for x in pd.date_range(A, B, freq="3MS")]; global_ = globals(); global_["_G"], global_["_R"] = G, R; J = list(zip(d, d[1:])); k = (G["t"] >= A) & (G["t"] < B)
        with get_context("fork").Pool(4) as Q: O = Q.map(_some, J, chunksize=1)
        print("costs", round(time.time() - t), "s", flush=True)
        for i, r in enumerate(R):
            cb = G["cost"].copy(); cs = G["cost"].copy()
            for (lo, hi), o in zip(J, O): q = (G["t"] >= lo) & (G["t"] < hi); cb[q], cs[q] = o[i]
            net, c, Q_ = L.run(G, W, cb, cs, .2, 1); x = E2.day(G, net, A, B); print(f"{r[0] * 1e4:.0f} bps off, moved every {r[1]} min, market after {r[2]} min, {r[3] * 1e4:.0f} bps through: {Z1.f1(x)} | {c[k].sum() / np.abs(Q_[k]).sum() * 1e4:.2f} bps a trade", flush=True)
    if sys.argv[1] == "around":      # z16.py around SET: the settings of the trading side, one at a time
        bk = ST.book(G); p = forecasts(G, sys.argv[2].split("+")); M = Z14.matrices(G, "2021-01-01", low=.05); H = {hl: Z14.matrices(G, "2021-01-01", hl, .4, low=.05) for hl in (90, 360)}; b0 = dict(lam=.7, kap=1.4, share=.35, mg=5., short=.05, wide=.25, least=3e6)
        def tr(m=M, **k): q = {**b0, **k}; U = Z1.universe(G, 400, q.pop("least")); return trade(G, bk, p, U, *m, q.pop("lam"), step=1, **q)
        J = [("as chosen", {})] + [(f"{a} {v:g}", {a: v}) for a, v in (("lam", .5), ("lam", .85), ("lam", 1.), ("kap", 1.), ("kap", 1.8), ("share", 0.), ("share", .2), ("share", .5), ("mg", 3.), ("mg", 4.), ("mg", 7.), ("short", .03), ("short", .08), ("wide", .15), ("least", 2e6), ("least", 5e6), ("least", 1e7))]
        Z1.go(G, P, [(n, lambda k=k: tr(**k)) for n, k in J] + [(f"correlations half-life {hl // 6} days", lambda m=m: tr(m)) for hl, m in H.items()], step=1)
    if sys.argv[1] == "corr":      # z16.py corr SET HALFLIFE_DAYS,SHARE_OF_ONE_MOVEMENT,LAM ...: correlations of the hourly moves, with decisions every hour
        bk = ST.book(G); p = forecasts(G, sys.argv[2].split("+")); U = Z1.universe(G, 400, 3e6); K = [tuple(float(y) for y in x.split(",")) for x in sys.argv[3:]]; H = {k: hourly(G, k[0], k[1]) for k in dict.fromkeys((a, b) for a, b, _ in K)}; print("matrices", round(time.time() - t), "s", flush=True)
        Z1.go(G, P, [(f"hourly moves, half-life {a:g} days, {b:.0%} one movement, x{c:g}", lambda m=H[a, b], c=c: trade(G, bk, p, U, *m, c, step=1, kap=1.4)) for a, b, c in K], step=1)
    if sys.argv[1] == "size":      # z16.py size SET: a faster measure of each coin's usual size for the risk (the forecasts stay in units of the 20-day one)
        bk = ST.book(G); p = forecasts(G, sys.argv[2].split("+")); U = Z1.universe(G, 400, 3e6); M = hourly(G, 5.); lc = np.log(pd.DataFrame(G["c"]).ffill(limit=3).values); r1 = pd.DataFrame(np.where(G["live"], np.clip(np.diff(lc, axis=0, prepend=np.nan), -.5, .5), np.nan)); e = {d: r1.pow(2).ewm(halflife=24 * d, min_periods=48).mean().values * 24 for d in (2, 5, 10, 20)}; v0 = G["vol"]
        def tr(var): v = np.sqrt(var); v = np.where(np.isfinite(v), np.clip(v, .3 * v0, 4 * v0), v0); return trade({**G, "vol": v}, bk, p * v0 / v, U, *M, .7, step=1, kap=1.4)
        Z1.go(G, P, [("20 days of 4-hour moves, as now", lambda: tr(v0 ** 2)), ("hourly 20 days", lambda: tr(e[20])), ("hourly 10 days", lambda: tr(e[10])), ("hourly 5 days", lambda: tr(e[5])), ("half as now, half 5 days", lambda: tr(.5 * v0 ** 2 + .5 * e[5])), ("half as now, half 2 days", lambda: tr(.5 * v0 ** 2 + .5 * e[2])), ("0.7 as now, 0.3 of 2 days", lambda: tr(.7 * v0 ** 2 + .3 * e[2])), ("a third each: now, 5, 2 days", lambda: tr((v0 ** 2 + e[5] + e[2]) / 3))], step=1)
    if sys.argv[1] == "since":      # z16.py since DATE SET SET ...: as sets, judged from DATE on, with the correlations of the last 5 days
        a = sys.argv[2]; bk = ST.book(G); U = Z1.universe(G, 400, 3e6) & (G["t"] >= pd.Timestamp(a) - pd.Timedelta(hours=1))[:, None]; M = hourly(G, 5.); k = (G["t"] >= a) & (G["t"] < B)
        def one(names):
            W = trade(G, bk, forecasts(G, names.split("+")), U, *M, .7, step=1, kap=1.4); o = []
            for n, (cb, cs) in P.items(): net, c, Q = L.run(G, W, cb, cs, .2, 1); o.append(f"{n} {Z1.f1(E2.day(G, net, str((pd.Timestamp(a) + pd.Timedelta(days=30)).date()), B))}")
            return f"{names[:60]:60s} " + " | ".join(o) + f" | {np.abs(Q[k]).sum() / k.sum() * 24:.2f} a day"
        global_ = globals(); global_["_one"] = one
        from multiprocessing import get_context
        with get_context("fork").Pool(3) as Q_: [print(x, flush=True) for x in Q_.imap(_go, sys.argv[3:])]
    if sys.argv[1] == "late":      # z16.py late SET: the orders placed 5, 10, 20, 30 minutes after the hour instead of 2; the forecasts of an hour before
        from multiprocessing import get_context
        bk = ST.book(G); U = Z1.universe(G, 400, 3e6); M = hourly(G, 5.); p = forecasts(G, sys.argv[2].split("+")); W = np.nan_to_num(trade(G, bk, p, U, *M, .7, step=1, kap=1.4)); p1 = np.vstack([np.full((1, p.shape[1]), np.nan), p[:-1]]); W1 = np.nan_to_num(trade(G, bk, p1, U, *M, .7, step=1, kap=1.4)); globals()["_G"] = G; d = [str(x.date()) for x in pd.date_range(A, B, freq="3MS")]; J = list(zip(d, d[1:])); n = lambda tag, w, C: print(f"{tag:44s} " + " | ".join(f"{r} {Z1.f1(E2.day(G, L.run(G, w, cb, cs, .2, 1)[0], A, B))}" for r, (cb, cs) in zip(P, C)), flush=True)
        n("orders 2 minutes after the hour", W, list(P.values())); n("forecasts an hour old", W1, list(P.values()))
        for m in (5, 10, 20, 30):
            with get_context("fork").Pool(2) as Q: O = Q.map(_late, [(*j, m) for j in J], chunksize=1)
            C = []
            for r in range(2):
                cb = G["cost"].copy(); cs = G["cost"].copy()
                for (lo, hi), o in zip(J, O): q = (G["t"] >= lo) & (G["t"] < hi); cb[q], cs[q] = o[r]
                C.append((cb, cs))
            n(f"orders {m} minutes after the hour", W, C)
    print(round(time.time() - t), "s")
