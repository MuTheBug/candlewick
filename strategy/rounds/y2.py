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
    if sys.argv[1] == "hundred":      # 100 dollars, profits left in, two years from each month of 2024; then the last two years drawn again in blocks of 20 days with only a part of the profit
        X = {}
        for n in ("the app with limit orders", "THE CANDIDATE", "THE CANDIDATE, 2 bps through"):
            w, c = CASES[n]; v = []
            for a in pd.date_range("2024-01-01", "2024-12-01", freq="MS"): s = L.grow(G, W[w], *c, 100., a, a + pd.DateOffset(years=2)); v.append((s.iloc[-1], (s / np.maximum(s.cummax(), 100.) - 1).min(), s.min()))
            e = np.array(v); X[n] = s; print(f"{n:32s} after two years {e[:, 0].min():,.0f} to {e[:, 0].max():,.0f}, middle {np.median(e[:, 0]):,.0f}; Dec 2024 to Nov 2026 {e[-1, 0]:,.0f} (its worst fall {e[-1, 1]:.0%}); worst fall of all {e[:, 1].min():.0%}; lowest point {e[:, 2].min():.0f}", flush=True)
        for n, s in X.items():
            d = np.log(s.resample("D").last().ffill()).diff().dropna(); rg = np.random.default_rng(0); i = rg.integers(0, len(d), (20000, 37)); o = []
            for k in (1., .5, .25, 0.): x = d.values - d.mean() * (1 - k); q = 100 * np.exp(x[((i[:, :, None] + np.arange(20)) % len(x)).reshape(20000, -1)[:, :730]].sum(1)); o.append(f"{k:.0%} of the profit: middle {np.median(q):,.0f}, 1 in 10 below {np.quantile(q, .1):,.0f}")
            print("  ", n, "|", "; ".join(o))
    if sys.argv[1] == "falls":      # why a very small account falls deeper: for each size and start month, what is left after two years, the worst fall and when; and how many coins it holds
        from multiprocessing import get_context
        S = pd.date_range("2024-01-01", "2024-12-01", freq="MS"); J = [(m, n, a) for m in (100., 200., 500., 2000.) for n in ("the app with limit orders", "THE CANDIDATE") for a in S]
        def job(j): m, n, a = j; w, c = CASES[n]; s = L.grow(G, W[w], *c, m, a, a + pd.DateOffset(years=2)); d = s / np.maximum(s.cummax(), m) - 1; t = d.idxmin(); return s.iloc[-1] / m, d.min(), str(s[:t].idxmax().date()), str(t.date()), s.min() / m
        with get_context("fork").Pool(4) as P: O = P.map(job, J, chunksize=1)
        for m in (100., 200., 500., 2000.):
            for n in ("the app with limit orders", "THE CANDIDATE"):
                q = [o for j, o in zip(J, O) if j[0] == m and j[1] == n]; print(f"${m:,.0f} {n:28s} x{np.median([x[0] for x in q]):.0f} in the middle; worst fall by start month " + " ".join(f"{x[1] * 100:.0f}" for x in q) + "; the deepest " + "{2} to {3}".format(*min(q, key=lambda x: x[1])) + f"; lowest {min(x[4] for x in q):.0%} of the money put in", flush=True)
    if sys.argv[1] == "mended":      # 100 dollars (or argv 2) with the app's exact rule for small orders and with the mended one, two years from each month of 2024, profits left in
        from multiprocessing import get_context
        m = float(sys.argv[2]) if len(sys.argv) > 2 else 100.; mk = L.TAKER + .5 * G["slip"].astype(float); w15 = ST.app(G, bk, p1, 1.5)[0]; K = {"the app now (market orders)": (w15, (mk, mk)), "the app with limit orders": (W["app"], C[0]), "THE CANDIDATE": (W["new"], C[0]), "THE CANDIDATE, 2 bps through": (W["new"], C[1])}
        J = [(n, r, a) for n in K for r in L.RULE for a in pd.date_range("2024-01-01", "2024-12-01", freq="MS")]
        def job(j): n, r, a = j; w, c = K[n]; s = L.grow(G, w, *c, m, a, a + pd.DateOffset(years=2), **L.RULE[r]); return s.iloc[-1], (s / np.maximum(s.cummax(), m) - 1).min(), s.min()
        with get_context("fork").Pool(4) as Q: O = Q.map(job, J, chunksize=1)
        for n in K:
            for r in L.RULE: e = np.array([o for j, o in zip(J, O) if j[:2] == (n, r)]); print(f"${m:,.0f} {n:28s} {r:7s} after two years {e[:, 0].min():,.0f} to {e[:, 0].max():,.0f}, middle {np.median(e[:, 0]):,.0f}, Dec 2024 to Nov 2026 {e[-1, 0]:,.0f}; worst falls {' '.join(f'{x * 100:.0f}' for x in e[:, 1])}; lowest point {e[:, 2].min():.0f}", flush=True)
    if sys.argv[1] == "doubt":      # would a mistake or luck show? the candidate and the app with limit orders: later, dearer, without the best coins, days and one side
        from multiprocessing import get_context
        old = L.TAKER + G["slip"].astype(float); late = lambda w, k: np.vstack([np.zeros((k, w.shape[1]), w.dtype), w[:-k]]); k4 = (G["t"] >= A) & (G["t"] < B)
        def made(w): net, c, Q = L.run(G, w, *C[0]); return Q
        def job(j):
            n, how = j; w, (cb, cs) = W[n], C[0]
            if how == "all at market, the slippage of the earlier tests": cb = cs = old
            if how == "everything twice as dear": cb, cs = 2 * cb, 2 * cs
            if how.startswith("traded"): h = int(how.split()[1]); w = late(w, h)
            if how.startswith("without its"):
                q = np.where(np.isfinite(w), w, 0.); gain = (q * (np.nan_to_num(G["r"]) - np.nan_to_num(G["pay"])))[k4].sum(0); w = w.copy(); w[:, np.argsort(-gain)[:10]] = 0.
            net, cost, Q = L.run(G, w, cb, cs); d = E2.day(G, net, A, B); return d.drop(d.sort_values().index[-10:]) if how.startswith("the ten best days") else d
        HOW = ["as tested", "all at market, the slippage of the earlier tests", "everything twice as dear", "traded 4 hours later", "traded 12 hours later", "without its ten best coins", "the ten best days left out"]; J = [(n, h) for h in HOW for n in ("app", "new")]
        with get_context("fork").Pool(4) as Q_: O = Q_.map(job, J, chunksize=1)
        f = lambda y: f"{y.mean() / y.std() * 365 ** .5:.2f} {T.month(y):+.1%} {-T.fall(y):+.0%}"
        for (n, h), d in zip(J, O): print(f"{h:50s} {'the app' if n == 'app' else 'CANDIDATE':9s} 2024: {f(d[:'2024-12-31'])} | 2025-01..2026-11: {f(d['2025-01-01':])}", flush=True)
