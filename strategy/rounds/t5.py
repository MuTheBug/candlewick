# eighth search, the tests on 2020-2026, each candidate once: B (five ideas chosen on the old years at a quarter of the risk) and C3 (settings picked again)
import json, sys, numpy as np, pandas as pd, old as O, newsig as N, engine as E, loop as K, bybit_search as B
from rounds.r1 import cap
from concurrent.futures import ProcessPoolExecutor
def vt(W, t): return S.vol_target(O.D.L, W, O.V.net(O.D.L, W), t, max_gross=1e9, max_w=1e9)
S = O.S
def F(W, t=.4): return cap(vt(np.nan_to_num(W), t), -.05)
def luck(x, base, a=K.A, b=K.C, n=5000, block=20):      # chance that the gain in Sharpe at equal volatility is luck, for one candidate alone
    i = K.held(base).index; m = (i >= a) & (i < b); u = lambda q: q[m] / q[m].std(); d = u(np.asarray(x)) - u(np.asarray(base)); T = len(d); rg = np.random.default_rng(0); s = rg.integers(0, T, (n, T // block + 1)); bt = d[((s[:, :, None] + np.arange(block)) % T).reshape(n, -1)[:, :T]].mean(1); return d.mean() * 365 ** .5, float(np.mean(bt - d.mean() >= d.mean()))
def sim(W, m=1.): return E.simulate(O.D.P, W, band=.2, cost_mult=m)["net"]
def job(a):
    if B.L is None: B.init(None)
    return sum(B.build(c) for c in a) / 50
if __name__ == "__main__":
    part = sys.argv[1]
    if part == "B":
        O.init(np.load(f"{E.D}/bybit_w0.npz")["W0"]); X, U = N.scores(N.PASSED); Z = {k: N.ranked(v, U) for k, v in X.items()}; Z["alts against BTC"] = N.altbtc(); Z = {k: vt(np.nan_to_num(w), .2) for k, w in Z.items()}; s = vt(sum(np.nan_to_num(w) for w in Z.values()), .2); m = vt(O.D.W0, .2); np.savez_compressed(f"{E.D}/five.npz", s=s)
        b, b2 = sim(O.fin(O.D.W0)), sim(O.fin(O.D.W0), 2.); K.line("the app's book", b)
        for q, nm in ((.25, "book + five new ideas at a quarter (candidate)"), (.125, "  neighbour: at an eighth"), (.5, "  neighbour: at a half")):
            W = F((1 - q) * m + q * s); x, x2 = sim(W), sim(W, 2.); K.save(nm.strip(), x); K.line(nm, x, b); K.line("     same at 2x costs", x2, b2); print("     luck, this one alone: gain %+.2f, p %.3f; 2025-26 only: gain %+.2f, p %.3f" % (luck(x, b) + luck(x, b, K.B)))
        K.line("the book at 2x costs", b2); x = sim(F(s)); K.save("five new ideas alone", x); K.line("five new ideas alone", x, b)
        for k, w in Z.items(): x = sim(F(w)); K.save(f"{k}, alone (8th)", x); K.line(f"{k}, alone", x, b)
        K.check(b)
    else:
        C = json.load(open("configs_repick.json"))["frozen"]
        with ProcessPoolExecutor(3) as ex: W = sum(ex.map(job, [C[p::6] for p in range(6)]))
        np.savez_compressed(f"{E.D}/repick_w0.npz", W0=W); O.init(np.load(f"{E.D}/bybit_w0.npz")["W0"]); sp = (("2024-01-01", "2026-12-01"), ("2024-01-01", "2025-01-01"), ("2025-01-01", "2026-12-01"), ("2020-07-01", "2024-01-01")); print("2024-01..2026-11 (the test), 2024, 2025-26, and 2020-07..2023-12 (tuned on)")
        for m in (1., 2.):
            b, x = sim(O.fin(O.D.W0), m), sim(O.fin(W), m); O.line(f"the app's 50{', 2x costs' if m > 1 else ''}", b, sp); O.line(f"picked again{', 2x costs' if m > 1 else ''}", x, sp)
            if m == 1: K.save("settings picked again", x); print("     luck over the test: gain %+.2f, p %.3f" % luck(x, b, "2024-01-01")); K.line("picked again", x, b)
            q = .5 * (O.D.W0 + W); y = sim(O.fin(q), m); O.line(f"mean of both{', 2x costs' if m > 1 else ''}", y, sp)
