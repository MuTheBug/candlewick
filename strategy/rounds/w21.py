# eleventh search: THE ONE TEST, 2024-01..2026-11, December 2026 beside it. Run once, with DATA=data/new, after second.py and second_fit.py for END=2026-12-22. usage: w21.py test | w21.py show
import os, sys
os.environ["UNI"] = ""; os.environ.setdefault("DATA", "data/new")
import numpy as np, pandas as pd, engine2 as E2, second_trade as ST
END = "2026-12-22"; TREES = ("y12", "y24", "y48", "e12", "e24", "e48"); NETS = ("net0", "net1", "net2", "net3"); SHARE, KAP = .5, 1.5; OLD = ("small12", "small", "small48", "h12", "base", "h48"); PART = (("2024", "2024-01-01", "2025-01-01"), ("2025-01..2026-11", "2025-01-01", "2026-12-01")); FULL = ("2024-01-01", "2026-12-01")
def at(x, fall):      # the average month if sized to that worst fall
    f = lambda k: (lambda e: ((e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min(), e[-1]))(np.cumprod(1 + np.maximum(np.asarray(x) * k, -.95))); lo, hi = .05, 8.
    for _ in range(40): c = (lo + hi) / 2; lo, hi = (c, hi) if -f(c)[0] < fall else (lo, c)
    return f(lo)[1] ** (30.4375 / len(x)) - 1
def fall(x): e = np.cumprod(1 + np.asarray(x)); return -(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min()
def month(x): return (1 + x).prod() ** (30.4375 / len(x)) - 1
def luck(new, old, n=5000, L=20): g = (new / new.std() - old / old.std()).values; N = len(g); s = np.random.default_rng(0).integers(0, N, (n, N // L + 1)); b = g[((s[:, :, None] + np.arange(L)) % N).reshape(n, -1)[:, :N]].mean(1); return g.mean() * 365 ** .5, np.mean(b - g.mean() >= g.mean())
def forecasts():
    d = os.path.join(os.path.dirname(os.path.abspath(E2.__file__)), "data"); z = np.load(f"{d}/s2_{END}_rows.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms")}; mean = lambda L: np.mean([np.load(f"{d}/s2_{END}_{n}.npy") for n in L], 0); o = np.load(f"{d}/v11_old.npz", allow_pickle=True); return Z, mean(TREES), mean(NETS), {k: o[k] for k in ("ti", "ci", "syms")}, o["p"]
def test():
    G = ST.grid(END); bk = ST.book(G); Z, tr, ne, Zo, po = forecasts(); on = lambda p: E2.onto(G, Z, p); app, alone = ST.app(G, bk, E2.onto(G, Zo, po)); f = lambda p: ST.second(G, bk, on(p), SHARE, KAP, False); mu = .5 * tr + .5 * ne
    W = {"the app as it is": app, "THE CANDIDATE": f(mu), "  old engine alone": alone, "  new engine alone": ST.second(G, bk, on(mu), 0., KAP, False), "  candidate, trees only": f(tr), "  candidate, networks only": f(ne)}; R = {(k, m): ST.daily(G, w, m, "2024-01-01", END)[0] for k, w in W.items() for m in (1., 2.)}; pd.to_pickle(R, f"{E2.D}/w21_test.pkl"); np.savez_compressed(f"{E2.D}/w21_w.npz", **{k.strip(): W[k].astype(np.float32) for k in ("the app as it is", "THE CANDIDATE")}, syms=G["syms"]); show(R)
def show(R):
    for m in (1., 2.):
        print(f"== costs x{m:.0f}: Sharpe, average month, months won, worst month, worst fall; average month at the app's worst fall")
        for k in dict.fromkeys(q[0] for q in R):
            o = []
            for t, a, b in PART: x, y = (R[n, m][a:b] for n in (k, "the app as it is")); x, y = x[x.index < b], y[y.index < b]; M = (1 + x).groupby(x.index.strftime("%Y-%m")).prod() - 1; o.append(f"{t}: {x.mean() / x.std() * 365 ** .5:.2f} {month(x):+.1%} {np.mean(M > 0):.0%} {M.min():+.0%} {-fall(x):+.0%}; {at(x, fall(y)):+.1%}")
            x, y = (R[n, m][FULL[0]:FULL[1]].iloc[:-1] for n in (k, "the app as it is")); g = luck(x, y); print(f"{k:28s} " + " | ".join(o) + ("" if k == "the app as it is" else f" | gain {g[0]:+.2f}, luck p {g[1]:.3f}, likeness {np.corrcoef(x, y)[0, 1]:.2f}"), flush=True)
    for k in ("the app as it is", "THE CANDIDATE"): x = R[k, 1.]; M = ((1 + x).groupby(x.index.strftime("%Y-%m")).prod() - 1) * 100; print(k, *[f"\n   {y}: " + " ".join(f"{v:+.0f}" for v in M[M.index.str[:4] == str(y)]) for y in (2024, 2025, 2026)], "(December to the 21st)")
if __name__ == "__main__": test() if sys.argv[1] == "test" else show(pd.read_pickle(f"{E2.D}/w21_test.pkl"))
