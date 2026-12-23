# twelfth test: THE ONE TEST of limit orders, 2024-01..2026-11. Run once, with DATA=data/new. Frozen in PROTOCOL12.md. usage: x14.py test | small | trades | measured | december
import os, sys; os.environ.setdefault("DATA", "data/new")
import numpy as np, pandas as pd, limits as L, engine2 as E2, second_trade as ST, rounds.w21 as T
A, B, END = "2024-01-01", "2026-12-01", "2026-12-22"; RULES = [(0., 1, 15, 0.), (0., 1, 15, 2e-4), (0., 1, 15, 5e-4)]; OLD, NEW = 1.5, .7
G = ST.grid(END); bk = ST.book(G); o = np.load(f"{L.HOME}/v11_old.npz", allow_pickle=True); p = E2.onto(G, {k: o[k] for k in ("ti", "ci", "syms")}, o["p"]); W = {k: ST.app(G, bk, p, k)[0] for k in (OLD, NEW)}; half = L.TAKER + .5 * G["slip"].astype(float); full = L.TAKER + G["slip"].astype(float); f = f"{L.HOME}/x14_costs.npz"
if not os.path.exists(f): M = L.matrix(G, A, B, RULES); np.savez(f, **{f"{s}{i}": m[j].astype(np.float32) for i, m in enumerate(M) for j, s in enumerate("bs")})
z = np.load(f); C = {i: (z[f"b{i}"].astype(float), z[f"s{i}"].astype(float)) for i in range(3)}
CASES = {"the app, market orders, half the slippage": (OLD, (half, half)), "THE CANDIDATE, a tick through": (NEW, C[0]), "THE CANDIDATE, 2 bps through": (NEW, C[1]), "  the candidate, 5 bps through": (NEW, C[2]), "  the app, market orders as assumed": (OLD, (full, full)), "  the app's own trades with limit orders": (OLD, C[0]), "  trading more, market orders, half": (NEW, (half, half))}
def line(R, ref):
    print("Sharpe, average month, months won, worst month, worst fall; average month at the app's worst fall")
    for k, x in R.items():
        r = []
        for t, a, b in (("2024", "2024-01-01", "2024-12-31"), ("2025-01..2026-11", "2025-01-01", "2026-11-30")): y, y0 = x[a:b], R[ref][a:b]; M = (1 + y).groupby(y.index.strftime("%Y-%m")).prod() - 1; r.append(f"{t}: {y.mean() / y.std() * 365 ** .5:.2f} {T.month(y):+.1%} {np.mean(M > 0):.0%} {M.min():+.0%} {-T.fall(y):+.0%}; {T.at(y, T.fall(y0)):+.1%}")
        g = T.luck(x, R[ref]); print(f"{k:42s} " + " | ".join(r) + ("" if k == ref else f" | gain {g[0]:+.2f}, luck p {g[1]:.4f}, likeness {np.corrcoef(x, R[ref])[0, 1]:.2f}"), flush=True)
if __name__ == "__main__":
    if sys.argv[1] == "test":
        R = {}; k = (G["t"] >= A) & (G["t"] < B)
        for n, (kap, (cb, cs)) in CASES.items(): net, cost, Q = L.run(G, W[kap], cb, cs); R[n] = E2.day(G, net, A, B); q = np.abs(Q[k]).sum(); print(f"{n:42s} trades {q / len(R[n]):.2f} a day at {cost[k].sum() / q * 1e4:.1f} bps, costs {cost[k].sum() / len(R[n]) * 30.44:.1%} a month")
        pd.to_pickle(R, f"{L.HOME}/x14_test.pkl"); ref = next(iter(R)); line(R, ref)
        for n in list(R)[:3]: M = ((1 + R[n]).groupby(R[n].index.strftime("%Y-%m")).prod() - 1) * 100; print(n, *[f"\n   {y}: " + " ".join(f"{v:+.0f}" for v in M[M.index.str[:4] == str(y)]) for y in (2024, 2025, 2026)])
    elif sys.argv[1] == "measured":      # with what single trades showed (x14.npz, 1,000 coin-days): market orders the fee and half the spread, limit orders halfway between first and last in the queue; by turnover a day: under 20M, 50M, 200M, over
        q = np.digitize(G["adv"], [2e7, 5e7, 2e8]); mk, li = np.array([6.7, 6.5, 6.0, 5.7])[q] * 1e-4, np.array([4.2, 3.4, 4.3, 2.5])[q] * 1e-4; R = {n: E2.day(G, L.run(G, W[kap], c)[0], A, B) for n, kap, c in (("the app, market orders", OLD, mk), ("THE CANDIDATE", NEW, li), ("  its own trades with limit orders", OLD, li), ("  trading more, market orders", NEW, mk))}; line(R, next(iter(R)))
    elif sys.argv[1] == "december":
        M = L.matrix(G, "2026-12-01", END, RULES[:2]); print("1 to 21 December 2026:", ", ".join(f"{n} {(1 + E2.day(G, L.run(G, np.where((G['t'] >= '2026-11-30')[:, None], W[kap], 0.), *c)[0], '2026-12-01', END)).prod() - 1:+.1%}" for n, kap, c in (("the app", OLD, (half, half)), ("the candidate", NEW, M[0]), ("the candidate, 2 bps through", NEW, M[1]))))
    elif sys.argv[1] == "trades":      # the candidate's own trades, for spread_sample.py
        tr = L.trades(G, W[NEW], A, B); w = L.windows(G, tr); t = G["t"][tr["t"]]; np.savez(f"{L.HOME}/x14.npz", slip=G["slip"][tr["t"], tr["i"]], adv=G["adv"][tr["t"], tr["i"]], day=np.asarray(t.values.astype("datetime64[D]")), hour=np.asarray(t.hour), syms=G["syms"], **tr, **w)
    else:
        for money in (200., 500., 1000., 5000.):
            R = {n: L.small(G, W[kap], *c, money, A, B)[0] for n, (kap, c) in list(CASES.items())[:3]}; print(f"${money:,.0f}"); line(R, next(iter(R)))
