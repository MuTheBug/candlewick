# twenty-third search: THE ONE TEST of PROTOCOL23.md, 2025-01..2026-11, December to the 21st beside it: the app 0.29.0 as it is (decided at the full hour, orders two minutes later) against the same app that decides MARK minutes into the hour before, sends its orders a minute later and lets the optimiser reckon with the cheaper trades (kap). The same models (those of January 2025, learning as they go), the same optimiser, the same limits. At Max and Extreme, $5,000 and $200, orders filled a tick or 2 bps through. Run once.
# usage: UNI=small DATA=data/new END=2026-12-22 k10.py dry (2024 with the models of its January, to check the script) | k10.py test
#        before: TO=2026-12-22 UNI=all k1.py panels MARK; UNI=all k7.py states 2025-2026; UNI=all k7.py make 2025-2026 MARK 2025-01-01 2027-01-01 (all of them readings and forecasts, nothing about what came of them)
import os, sys, time; os.environ.setdefault("UNI", "small"); os.environ.setdefault("DATA", "data/new"); os.environ.setdefault("END", "2026-12-22"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.b1 as B1, rounds.a3 as A3, rounds.d1 as D1, rounds.g2 as G2, rounds.z41 as Z41, rounds.k2 as K2, engine2 as E2; from multiprocessing import get_context
FROZEN = dict(mark=57, kap=1.1)      # minutes into the hour at which the book is decided; what the optimiser asks a trade to bring back, in times of its cost (the app: 1.4)
CAPS = dict(mg=10., wide=.5, short=.1); LEVEL = {"Max": dict(target=.8, eta=.02, **CAPS), "Extreme": dict(target=1.2, eta=.02, **CAPS)}; COSTS = ("limit", "2 bps through"); OUT = f"{G2.Z.D}/k10_test.pkl"; NAMES = ("app", "new")
def book(j): l, n = j; return j, np.nan_to_num(A3.trade(_X[n], _p[n], **{**Z41.FROZEN["set"], **LEVEL[l], **(dict(kap=FROZEN["kap"]) if n == "new" else {})})).astype(np.float32)
def one(j):      # the hours by the full hour a decision is made for
    l, n, m, c = j; X = _X[n]; on = pd.Timedelta(minutes=60 - FROZEN["mark"] if n == "new" else 0); h, k, g = D1.small({**X, "G": {**X["G"], "t": pd.DatetimeIndex(X["G"]["t"]) + on}}, _W[l, n], 2., m, A, B, costs=c, **(dict(even=.5) if m <= 500 else {})); return j, D1.days(h), f"holds {g.mean():.2f}x, {k[1]:.0f} orders and {k[2]:.1f}x a day"
def line(d): u = d[:LAST]; return f"{D1.month(u):+.1%} a month (" + ", ".join(f"{n} {D1.month(u[a:b]):+.1%}" for n, a, b in PARTS) + f"), Sharpe {D1.sharpe(u):.2f}, worst fall {D1.fall(u):.0%}, worst day {u.min():.0%}"
def bymonth(d): m = d[:LAST].resample("MS").apply(lambda x: (1 + x).prod() - 1) * 100; return " / ".join(f"{y}: " + " ".join(f"{v:+.0f}" for v in m[m.index.year == y]) for y in sorted(set(m.index.year)))
if __name__ == "__main__":
    t0 = time.time(); assert FROZEN["mark"], "nothing frozen"; dry = ARGS[0] == "dry"
    if dry: A, B, LAST, PARTS = "2024-01-01", "2025-01-01", "2024-12-31", (("first half", "2024-01", "2024-06"), ("second half", "2024-07", "2024-12")); k = 2; X = G2.Z.load(2); p = np.load("/dev/shm/i7_2.npy").astype(float)
    else: assert ARGS[0] == "test" and not os.path.exists(OUT), "the test has been run"; assert "## The candidate, frozen" in open(f"{os.path.dirname(os.path.dirname(os.path.abspath(__file__)))}/PROTOCOL23.md").read(); A, B, LAST, PARTS = "2025-01-01", "2026-12-22", "2026-11-30", (("2025", "2025-01", "2025-12"), ("2026", "2026-01", "2026-11-30"), ("Jun-Nov 2026", "2026-06", "2026-11-30")); k = 3; X, p = B1.load(3); X["B"] = "2026-12-22"
    K2.KIND = "app"; m = FROZEN["mark"]; Y = K2.moved(X, k, m, 1); q = K2.ahead({**Y, "A": "2024-11-01"} if not dry else Y, m, "L"); g = X["G"]["t"] < np.datetime64(A); w = g & ~np.isfinite(q).any(1); q[w] = p[w]; print("rows of the weeks before", int(g.sum()), "of them with the app's forecasts", int(w.sum())); _X, _p = {"app": X, "new": Y}, {"app": p, "new": q}; s = np.isfinite(p[1:]) & np.isfinite(q[:-1]) & ~g[1:, None]; print(f"forecasts at the cut for {np.isfinite(q[:-1])[np.isfinite(p[1:]) & ~g[1:, None]].mean():.4f} of the app's, likeness {np.corrcoef(p[1:][s], q[:-1][s])[0, 1]:.4f}, width {q[:-1][s].std() / p[1:][s].std():.3f}", round(time.time() - t0), "s", flush=True)
    with get_context("fork").Pool(2) as Q: _W = dict(Q.imap_unordered(book, [(l, n) for l in LEVEL for n in NAMES]))
    print("books", round(time.time() - t0), "s", flush=True)
    with get_context("fork").Pool(3) as Q: S = {j: (d, s) for j, d, s in Q.imap_unordered(one, [(l, n, m, c) for m in (5000., 200.) for l in LEVEL for n in NAMES for c in COSTS])}
    dry or pd.to_pickle(dict(R=S), OUT); ok = []
    for m in (5000., 200.):
        for l in LEVEL:
            for c in COSTS:
                (a, x_), (b, y_) = S[l, "app", m, c], S[l, "new", m, c]; u, v = a[:LAST], b[:LAST]; luck = float(Z41.alone(np.log1p(v) - np.log1p(u))); g = {n: D1.month(v[i:k]) - D1.month(u[i:k]) for n, i, k in PARTS}; deep = D1.fall(u) - D1.fall(v); ds = D1.sharpe(v) - D1.sharpe(u)
                print(f"{l}, ${m:,.0f}, {c}\n   the app: {line(a)}; {x_}\n   the new: {line(b)}; {y_}\n   luck p {luck:.4f}, fall {deep * 100:+.1f} points, Sharpe {ds:+.2f} ({'%+.2f, p %.3f' % G2.T.luck(v, u)} at equal swings)" + ("" if dry else f" | 1 to 21 December: {(1 + a['2026-12':]).prod() - 1:+.1%} | {(1 + b['2026-12':]).prod() - 1:+.1%}"), flush=True)
                if not dry and l == "Max": ok.append(bool(all(x > 0 for x in g.values()) and deep <= (.03 if m > 500 else .05) and ds > 0 and (luck <= .01 or m <= 500)))
    for l in LEVEL: print(f"{l}, $200, by month\n   the app {bymonth(S[l, 'app', 200., 'limit'][0])}\n   the new {bymonth(S[l, 'new', 200., 'limit'][0])}")
    dry or print("PASSED:", all(ok), ok); print(round(time.time() - t0), "s")
