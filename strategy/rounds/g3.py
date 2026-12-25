# twentieth search: THE ONE TEST of PROTOCOL20.md, 2025-01..2026-11, December to the 21st beside it: the app 0.29.0 with a trust in its longs, at Max and Extreme, $5,000 and $200. Run once.
# usage: UNI=small DATA=data/new END=2026-12-22 g3.py dry (the same on 2024, to check the script) | g3.py test
import os, sys, time; os.environ.setdefault("UNI", "small"); os.environ.setdefault("DATA", "data/new"); os.environ.setdefault("END", "2026-12-22"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.b1 as B1, rounds.a3 as A3, rounds.d1 as D1, rounds.g2 as G2, rounds.z41 as Z41; from multiprocessing import get_context
FROZEN = dict(hl=30, n0=0, tilt=True, dead=.6, win=60)      # frozen on 25 December 2026
CAPS = dict(mg=10., wide=.5, short=.1); LEVEL = {"Max": dict(target=.8, eta=.02, **CAPS), "Extreme": dict(target=1.2, eta=.02, **CAPS)}; COSTS = ("limit", "2 bps through"); OUT = f"{G2.Z.D}/g3_test.pkl"
def one(j): l, n, m, c = j; h, k, g = D1.small(_X, _W[l, n], 2., m, A, B, costs=c, **(dict(even=.5) if m <= 500 else {})); return j, D1.days(h), f"holds {g.mean():.2f}x, {k[1]:.0f} orders and {k[2]:.1f}x a day"
def line(d): u = d[:LAST]; return f"{D1.month(u):+.1%} a month (" + ", ".join(f"{n} {D1.month(u[a:b]):+.1%}" for n, a, b in PARTS) + f"), Sharpe {D1.sharpe(u):.2f}, worst fall {D1.fall(u):.0%}, worst day {u.min():.0%}"
def bymonth(d): m = d[:LAST].resample("MS").apply(lambda x: (1 + x).prod() - 1) * 100; return " / ".join(f"{y}: " + " ".join(f"{v:+.0f}" for v in m[m.index.year == y]) for y in sorted(set(m.index.year)))
if __name__ == "__main__":
    t0 = time.time(); dry = ARGS[0] == "dry"
    if dry: A, B, LAST, PARTS = "2024-01-01", "2025-01-01", "2024-12-31", (("first half", "2024-01", "2024-06"), ("second half", "2024-07", "2024-12"), ("last quarter", "2024-10", "2024-12")); _X = G2.Z.load(2); p = np.load(f"{G2.Z.D}/a1_2.npz")["p"].astype(float)
    else: assert ARGS[0] == "test" and not os.path.exists(OUT), "the test has been run"; A, B, LAST, PARTS = "2025-01-01", "2026-12-22", "2026-11-30", (("2025", "2025-01", "2025-12"), ("2026", "2026-01", "2026-11-30"), ("Jun-Nov 2026", "2026-06", "2026-11-30")); _X, p = B1.load(3)
    G = _X["G"]; K = G2.trust(G, p, **FROZEN); q = G2.apply(G, p, K); t = pd.DatetimeIndex(G["t"]); kl = pd.Series(K[0], t)[A:LAST]; print("trust in the longs by month:", " ".join(f"{m.strftime('%y-%m')} {v:.2f}" for m, v in kl.resample("MS").mean().items()), round(time.time() - t0), "s", flush=True)
    book = lambda x, l: np.nan_to_num(A3.trade(_X, x, **{**Z41.FROZEN["set"], **LEVEL[l]})).astype(np.float32); _W = {(l, n): book(x, l) for l in LEVEL for n, x in (("app", p), ("new", q))}; print("books", round(time.time() - t0), "s", flush=True)
    with get_context("fork").Pool(4) as Q: R = {j: (d, s) for j, d, s in Q.imap_unordered(one, [(l, n, m, c) for m in (5000., 200.) for l in LEVEL for n in ("app", "new") for c in COSTS])}
    dry or pd.to_pickle(dict(R=R, K=K, t=t), OUT); ok = []
    for m in (5000., 200.):
        for l in LEVEL:
            for c in COSTS:
                (a, x), (b, y) = R[l, "app", m, c], R[l, "new", m, c]; u, v = a[:LAST], b[:LAST]; luck = float(Z41.alone(np.log1p(v) - np.log1p(u))); g = {n: D1.month(v[i:k]) - D1.month(u[i:k]) for n, i, k in PARTS}; deep = D1.fall(u) - D1.fall(v)
                print(f"{l}, ${m:,.0f}, {c}\n   the app: {line(a)}; {x}\n   the new: {line(b)}; {y}\n   luck p {luck:.3f}, fall {deep * 100:+.1f} points" + ("" if dry else f" | 1 to 21 December: {(1 + a['2026-12':]).prod() - 1:+.1%} | {(1 + b['2026-12':]).prod() - 1:+.1%}"), flush=True)
                if not dry: ok.append(g["2026"] > 0 and g["Jun-Nov 2026"] > 0 and g["2025"] >= -.03 and deep <= (.03 if m > 500 else .05) and (luck <= .10 or m <= 500))
    for l in LEVEL: print(f"{l}, $200, by month\n   the app {bymonth(R[l, 'app', 200., 'limit'][0])}\n   the new {bymonth(R[l, 'new', 200., 'limit'][0])}")
    dry or print("PASSED:", all(ok), ok); print(round(time.time() - t0), "s")
