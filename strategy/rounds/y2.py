# thirteenth search: THE ONE TEST, 2024-01..2026-11, December to the 21st beside it. Run once, with DATA=data/new, after the candidate is frozen in PROTOCOL13.md. usage: y2.py test | small | hundred      VERSION=p: the second engine without open interest (not the candidate)
import os, sys; os.environ.setdefault("DATA", "data/new")
import numpy as np, pandas as pd, limits as L, engine2 as E2, second_trade as ST, rounds.w21 as T
A, B, END = "2024-01-01", "2026-12-01", "2026-12-22"; RULES = [(0., 1, 15, 0.), (0., 1, 15, 2e-4)]; V = os.environ.get("VERSION", ""); KAP, SHARE = .7, .5
G = ST.grid(END); bk = ST.book(G); o = np.load(f"{L.HOME}/v11_old.npz", allow_pickle=True); p1 = E2.onto(G, {k: o[k] for k in ("ti", "ci", "syms")}, o["p"]); z = np.load(f"{L.HOME}/s2_{END}_rows.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms")}; g = lambda N: np.mean([np.load(f"{L.HOME}/s2_{END}{V}_{n}.npy") for n in N], 0); p2 = np.where(G["U"], E2.onto(G, Z, .5 * g(T.TREES) + .5 * g(T.NETS)), np.nan); p = np.where(np.isfinite(p1) & np.isfinite(p2), .5 * p1 + .5 * p2, np.where(np.isfinite(p2), p2, p1))
W = {"app": ST.app(G, bk, p1, KAP)[0], "new": ST.second(G, bk, p, SHARE, KAP, False), "one": ST.second(G, bk, p1, SHARE, KAP, False)}; f = f"{L.HOME}/y2_costs.npz"
if not os.path.exists(f): M = L.matrix(G, A, END, RULES); np.savez(f, **{f"{s}{i}": m[j].astype(np.float32) for i, m in enumerate(M) for j, s in enumerate("bs")})
z = np.load(f); C = {i: (z[f"b{i}"].astype(float), z[f"s{i}"].astype(float)) for i in range(2)}
CASES = {"the app with limit orders": ("app", C[0]), "THE CANDIDATE": ("new", C[0]), "  the app, 2 bps through": ("app", C[1]), "THE CANDIDATE, 2 bps through": ("new", C[1]), "  the app's engine, one optimiser": ("one", C[0])}
def line(R):
    print("Sharpe, average month, months won, worst month, worst fall; average month at the worst fall of the app with limit orders")
    for k, x in R.items():
        ref = "  the app, 2 bps through" if "2 bps" in k else "the app with limit orders"; r = []
        for t, a, b in (("2024", "2024-01-01", "2024-12-31"), ("2025-01..2026-11", "2025-01-01", "2026-11-30")): y, y0 = x[a:b], R[ref][a:b]; M = (1 + y).groupby(y.index.strftime("%Y-%m")).prod() - 1; r.append(f"{t}: {y.mean() / y.std() * 365 ** .5:.2f} {T.month(y):+.1%} {np.mean(M > 0):.0%} {M.min():+.0%} {-T.fall(y):+.0%}; {T.at(y, T.fall(y0)):+.1%}")
        u, v = x[A:"2026-11-30"], R[ref][A:"2026-11-30"]; gn = T.luck(u, v); print(f"{k:34s} " + " | ".join(r) + ("" if k == ref else f" | gain {gn[0]:+.2f}, luck p {gn[1]:.4f}, likeness {np.corrcoef(u, v)[0, 1]:.2f}"), flush=True)
if __name__ == "__main__":
    if sys.argv[1] == "test":
        R = {}; k = (G["t"] >= A) & (G["t"] < B)
        for n, (w, (cb, cs)) in CASES.items(): net, cost, Q = L.run(G, W[w], cb, cs); R[n] = E2.day(G, net, A, END); q = np.abs(Q[k]).sum(); print(f"{n:34s} trades {q / 1065:.2f} a day at {cost[k].sum() / q * 1e4:.1f} bps")
        pd.to_pickle(R, f"{L.HOME}/y2_test{V}.pkl"); line(R)
        for n in list(R)[:2]: M = ((1 + R[n]).groupby(R[n].index.strftime("%Y-%m")).prod() - 1) * 100; print(n, *[f"\n   {y}: " + " ".join(f"{v:+.0f}" for v in M[M.index.str[:4] == str(y)]) for y in (2024, 2025, 2026)], "(December to the 21st)")
    if sys.argv[1] == "small":
        for money in (200., 1000.): print(f"${money:,.0f}"); line({n: L.small(G, W[w], *c, money, A, B)[0] for n, (w, c) in list(CASES.items())[:4]})
