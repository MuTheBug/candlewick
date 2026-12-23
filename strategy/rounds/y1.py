# thirteenth search, on 2021-07..2023-12 only. usage: y1.py costs | y1.py hours [NAMES] | ...
import os, sys, numpy as np, pandas as pd, limits as L, engine2 as E2, second_trade as ST
from rounds.w2 import table, A, B
D = E2.D
def costs(G, hours=(0, 1, 2, 3), first=2):
    f = f"{D}/y1_costs{'' if first == 2 else first}.npz"
    if not os.path.exists(f): (b1, s1), (b2, s2) = L.matrix(G, A, B, [(0., 1, 15, 0.), (0., 1, 15, 2e-4)], hours=hours, first=first); np.savez(f, b1=b1.astype(np.float32), s1=s1.astype(np.float32), b2=b2.astype(np.float32), s2=s2.astype(np.float32))
    z = np.load(f); return {"limit": (z["b1"].astype(float), z["s1"].astype(float)), "2 bps through": (z["b2"].astype(float), z["s2"].astype(float))}
def f1(d): e = np.cumprod(1 + d.values); m = (1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1; return f"{e[-1] ** (30.4375 / len(e)) - 1:+.1%} (SR {d.mean() / d.std() * 365 ** .5:.2f}, fall {(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min():.0%}, worst month {m.min():+.0%})"
def show(tag, G, W, PAY, step, band=.2):
    o = []
    for n, (cb, cs) in PAY.items(): net, c, Q = L.run(G, W, cb, cs, band, step); d = E2.day(G, net, A, B); k = (G["t"] >= A) & (G["t"] < B); o.append(f"{n} {f1(d)}"); y = " ".join(f"{(1 + d[str(q)]).prod() ** (30.4375 / len(d[str(q)])) - 1:+.1%}" for q in (2021, 2022, 2023)) if len(o) == 1 else y; pays = c[k].sum() / np.abs(Q[k]).sum() * 1e4 if len(o) == 1 else pays
    print(f"{tag:44s} trades {np.abs(Q[k]).sum() / 914:.2f} a day at {pays:.1f} bps | " + " | ".join(o) + f" | by year {y}", flush=True)
def half(G, bk, mu, v, U, kap, step, share=.5): e = E2.sized(G, E2.raw(mu, v, G["cost"], G["r"], U, ST.NO, 1, kap, ST.RISK, step, 0, 1)); return E2.sized(G, share * bk + (1 - share) * e)      # the app's way: the engine apart, then mixed
if __name__ == "__main__":
    G = ST.grid(B); bk = ST.book(G)
    if sys.argv[1] == "costs": P = costs(G); m = (G["t"] >= A) & (G["t"] < B); print({h: [round(float(np.nanmean(x[m & ((np.arange(G["n"]) + 1) % 4 == h)][G["U"][m & ((np.arange(G["n"]) + 1) % 4 == h)]])) * 1e4, 2) for x in P["limit"]] for h in range(4)}, "bps, all coins alike, buying and selling, by hour of the window")
    if sys.argv[1] == "hours":
        P = costs(G); Z = table(); f = lambda names: E2.neutral(G, E2.onto(G, Z, np.mean([np.load(f"{D}/w2_{n}.npy") for n in names], 0)) * G["vol"])
        for names in (("small12", "small24", "small48", "h12", "h24", "h48"),):
            mu, U, v = f(names); print(" + ".join(names))
            for step in (4, 2, 1):
                for kap in (1., .7, .5): show(f"  every {step} h, x{kap:g}", G, half(G, bk, mu, v, U, kap, step), P, step)
    if sys.argv[1] == "second":      # the second engine's forecasts, the first's, and both, traded through one optimiser or the app's way
        from rounds.v7 import mixed
        P = costs(G); e = np.load(f"{D}/relearn_{B}.npz", allow_pickle=True); p1 = E2.onto(G, {k: e[k] for k in ("ti", "ci", "syms")}, mixed()); z = np.load(f"{D}/s2_{B}_rows.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms")}; g = lambda L_: np.mean([np.load(f"{D}/s2_{B}_{n}.npy") for n in L_], 0); T_ = ("y12", "y24", "y48", "e12", "e24", "e48"); N_ = ("net0", "net1", "net2", "net3"); p2 = E2.onto(G, Z, .5 * g(T_) + .5 * g(N_)); p2 = np.where(G["U"], p2, np.nan)
        sd = lambda x: np.nanstd(np.where(G["U"], x, np.nan)); print("spread of the forecasts", round(float(sd(p1)), 4), round(float(sd(p2)), 4)); F = {"first engine": p1, "second engine": p2, "both, half each": np.where(np.isfinite(p1) & np.isfinite(p2), .5 * p1 + .5 * p2, np.where(np.isfinite(p2), p2, p1)), "both, a third and two": np.where(np.isfinite(p1) & np.isfinite(p2), p1 / 3 + p2 * 2 / 3, np.where(np.isfinite(p2), p2, p1))}
        for n, p in F.items():
            mu, U, v = E2.neutral(G, p * G["vol"])
            for kap in (1., .7, .5): show(f"{n}, apart then mixed, x{kap:g}", G, half(G, bk, mu, v, U, kap, 4), P, 4); show(f"{n}, one optimiser, x{kap:g}", G, ST.second(G, bk, p, .5, kap, False), P, 4)
    if sys.argv[1] in ("split", "sooner"):
        from rounds.v7 import mixed
        P = costs(G); e = np.load(f"{D}/relearn_{B}.npz", allow_pickle=True); p1 = E2.onto(G, {k: e[k] for k in ("ti", "ci", "syms")}, mixed()); z = np.load(f"{D}/s2_{B}_rows.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms")}; g = lambda L_: np.mean([np.load(f"{D}/s2_{B}_{n}.npy") for n in L_], 0); p2 = np.where(G["U"], E2.onto(G, Z, .5 * g(("y12", "y24", "y48", "e12", "e24", "e48")) + .5 * g(("net0", "net1", "net2", "net3"))), np.nan); p = np.where(np.isfinite(p1) & np.isfinite(p2), .5 * p1 + .5 * p2, np.where(np.isfinite(p2), p2, p1))
        if sys.argv[1] == "split":
            for sh in (0., .25, .35, .5, .65, .8): show(f"both engines, daily book {sh:.0%} of the risk", G, ST.second(G, bk, p, sh, .7, False), P, 4)
            show("the daily book alone", G, bk, P, 4); d1 = E2.day(G, L.run(G, ST.second(G, bk, p, 0., .7, False), *P["limit"])[0], A, B); d2 = E2.day(G, L.run(G, bk, *P["limit"])[0], A, B); print("likeness of the two, day by day:", round(float(np.corrcoef(d1, d2)[0, 1]), 2))
        else:
            W = ST.second(G, bk, p, .5, .7, False); PS = {1: costs(G, (0,), 1), 2: P, 3: costs(G, (0,), 3), 5: costs(G, (0,), 5), 10: costs(G, (0,), 10)}
            for f_, P_ in PS.items(): show(f"the first order {f_} min after the decision", G, W, P_, 4)
    if sys.argv[1] == "plain":      # the second engine without open interest and accounts, in the final mix; and how alike the two versions are
        from rounds.v7 import mixed
        P = costs(G); e = np.load(f"{D}/relearn_{B}.npz", allow_pickle=True); p1 = E2.onto(G, {k: e[k] for k in ("ti", "ci", "syms")}, mixed()); z = np.load(f"{D}/s2_{B}_rows.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms")}; T_, N_ = ("y12", "y24", "y48", "e12", "e24", "e48"), ("net0", "net1", "net2", "net3"); q = {}
        for v_ in ("", "p"): g = lambda L_: np.mean([np.load(f"{D}/s2_{B}{v_}_{n}.npy") for n in L_], 0); q[v_] = np.where(G["U"], E2.onto(G, Z, .5 * g(T_) + .5 * g(N_)), np.nan)
        k = np.isfinite(q[""]) & np.isfinite(q["p"]); print("likeness of the two versions' forecasts", round(float(np.corrcoef(q[""][k], q["p"][k])[0, 1]), 3))
        for v_, n in (("", "with open interest"), ("p", "candles and funding only")):
            p2 = q[v_]; p = np.where(np.isfinite(p1) & np.isfinite(p2), .5 * p1 + .5 * p2, np.where(np.isfinite(p2), p2, p1)); show(f"second engine alone, {n}", G, ST.second(G, bk, p2, .5, .7, False), P, 4); show(f"both engines, {n}", G, ST.second(G, bk, p, .5, .7, False), P, 4)
    if sys.argv[1] == "tiny":      # accounts under 200 dollars: what the smallest order (5 dollars) and the limit for a coin sold short (5%) do to them, and two ways around it. y1.py tiny [app]
        from multiprocessing import get_context
        from rounds.v7 import mixed
        P = costs(G)["limit"]; e = np.load(f"{D}/relearn_{B}.npz", allow_pickle=True); p1 = E2.onto(G, {k: e[k] for k in ("ti", "ci", "syms")}, mixed()); z = np.load(f"{D}/s2_{B}_rows.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms")}; g = lambda L_: np.mean([np.load(f"{D}/s2_{B}_{n}.npy") for n in L_], 0); p2 = np.where(G["U"], E2.onto(G, Z, .5 * g(("y12", "y24", "y48", "e12", "e24", "e48")) + .5 * g(("net0", "net1", "net2", "net3"))), np.nan); p = np.where(np.isfinite(p1) & np.isfinite(p2), .5 * p1 + .5 * p2, np.where(np.isfinite(p2), p2, p1))
        W = ST.app(G, bk, p1, .7)[0] if "app" in sys.argv else ST.second(G, bk, p, .5, .7, False); full = E2.day(G, L.run(G, W, *P)[0], A, B); print("any size:", f1(full)); MON = (60., 80., 100., 150., 200.); RU = [(.5, 0.)] + [(x0, up) for up in (.1, .15) for x0 in (.5, .25, 0.)]; J = [(m, *r) for m in MON for r in RU]
        if "rule" in sys.argv: MON = (51., 60., 80., 100., 110., 150., 200., 500.); J = [(m, r) for m in MON for r in L.RULE]
        def job(j): d, held, turn, num = L.small(G, W, *P, j[0], A, B, **(L.RULE[j[1]] if len(j) == 2 else dict(x0=j[1], up=j[2]))); d = d[A:B]; return d, held
        with get_context("fork").Pool(4) as Q: O = Q.map(job, J, chunksize=1)
        if "rule" in sys.argv: [print(f"${m:,.0f} {r:7s} {f1(d)}; {held:.0f} coins; follows the full book {np.corrcoef(d, full.reindex(d.index).fillna(0))[0, 1]:.2f}") for (m, r), (d, held) in zip(J, O)]; sys.exit()
        for (m, x0, up), (d, held) in zip(J, O): k = full.index.intersection(d.index); print(f"${m:,.0f} " + ("as the app does it          " if not up else f"short up to {up:.0%}, from {x0:4.0%} of an order") + f" {f1(d)}; {held:.0f} coins; follows the full book {np.corrcoef(d[k], full[k])[0, 1]:.2f}", flush=True)
