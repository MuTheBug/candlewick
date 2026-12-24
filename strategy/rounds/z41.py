# fifteenth search: THE ONE TEST, 2025-01..2026-11, December to the 21st beside it. Run once, after the candidate is frozen in PROTOCOL15.md. usage: UNI=all DATA=data/new z41.py test | UNI=all z41.py dry (the same script on 2024, to check it)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, limits as L, engine2 as E2, rounds.w21 as T, rounds.z33 as Z, rounds.z36 as Y
FROZEN = dict(mix="qm_y8+qn_y8+qm_y12+qn_y12+4*n:y8,y12,y24~1*qj_x24", set=dict(least=1.5e6, top=400, short=.05, by=.5, wide=.25, a=1., S0=.65, hs=24., lo=.4, hi=2., days=30., share=.2, kap=1.4, lam=.7, target=.4, mg=5.))      # frozen on 24 December 2026
BASE = dict(mix="qm_y8+qn_y8+qm_y12+qn_y12+qm_y24+qm_e24+qmplace_net0+qmplace_net1", set=dict(least=3e6, by=0., a=0.))      # the fourteenth search's candidate without its stop
APP = f"{os.path.dirname(os.path.dirname(os.path.abspath(__file__)))}/data/y2_test.pkl"
def held(G, W, cb, cs):      # each coin's profit after costs, every hour
    net, c, Q = L.run(G, W, cb, cs, .2, 1); pos = np.zeros(W.shape); q = np.zeros(W.shape[1])
    for i in range(len(W)): q = q + Q[i]; pos[i] = q; q = q * (1 + np.nan_to_num(G["r"][i])) / max(1 + net[i], .05)      # as shares of the account, which has changed too
    each = pos * np.nan_to_num(G["r"] - G["pay"]) - np.where(Q > 0, Q * cb, -Q * cs); assert np.abs(each.sum(1) - net).max() < 1e-4, "the parts do not add up"; return net, each, pos
def alone(x, n=5000, l=20): x = x.values; N = len(x); s = np.random.default_rng(0).integers(0, N, (n, N // l + 1)); b = x[((s[:, :, None] + np.arange(l)) % N).reshape(n, -1)[:, :N]].mean(1); return np.mean(b - x.mean() >= x.mean())      # luck: 20-day blocks
def run(X, last):
    G = X["G"]; R = {}; S = {}; F = {}
    for n, c in (("THE CANDIDATE", FROZEN), ("search 14 without the stop", BASE)):
        p = F[c["mix"]] = Z.forecast(X, c["mix"]) if c["mix"] not in F else F[c["mix"]]; W = Y.trade(X, p, **c["set"])
        for r, (cb, cs) in X["P"].items():
            net, each, pos = held(G, W, cb, cs); tag = n + (", 2 bps through" if r != "limit" else ""); R[tag] = E2.day(G, net, X["A"], X["B"])
            if n == "THE CANDIDATE": S[r] = {k: (pd.Series(np.where(m, each, 0.).sum(1), G["t"]).resample("D").sum()[X["A"]:last], (np.abs(pos) * m).sum() / np.abs(pos).sum()) for k, m in (("coins from $1M to $3M a day", G["adv"] < 3e6), ("coins over $3M a day", G["adv"] >= 3e6))}
        w = W[int(np.searchsorted(G["t"], pd.Timestamp(X["A"]))):]; print(f"{n}: coins held {(np.abs(w) > 1e-4).sum(1).mean():.0f}, gross {np.abs(w).sum(1).mean():.1f}, net {w.sum(1).mean():+.2f}", flush=True)
    return R, S
if __name__ == "__main__":
    t = time.time(); dry = sys.argv[1] == "dry"; k = 2 if dry else 3; f = f"{Z.D}/z41_test.pkl"; a, last = ("2024-01-01", "2024-12-31") if dry else ("2025-01-01", "2026-11-30")
    if dry: FROZEN.update(BASE) if not FROZEN["mix"] else None
    else: assert FROZEN["mix"], "nothing frozen"; assert not os.path.exists(f), "the test has been run"
    if not os.path.exists(f"{Z.D}/z33_{k}.pkl"): os.environ["DATA"] = "data/new"; Z.make(k)
    R, S = run(Z.load(k), last); o = pd.read_pickle(APP); R = {"the app 0.24.0": o["THE CANDIDATE"][a:], "the app 0.24.0, 2 bps through": o["THE CANDIDATE, 2 bps through"][a:], **R}; dry or pd.to_pickle((R, S), f)
    print("Sharpe, average month, months won, worst month, worst fall; average month at the app's worst fall; fair (z36.py)")
    for n, x in R.items(): ref = "the app 0.24.0" + (", 2 bps through" if "2 bps" in n else ""); y, y0 = x[a:last], R[ref][a:last]; M = (1 + y).groupby(y.index.strftime("%Y-%m")).prod() - 1; g = T.luck(y, y0); print(f"{n:42s} {y.mean() / y.std() * 365 ** .5:.2f} {T.month(y):+.1%} {np.mean(M > 0):.0%} {M.min():+.0%} {-T.fall(y):+.0%}; {T.at(y, T.fall(y0)):+.1%}; {Y.fair(y):.1%}" + ("" if n == ref else f" | gain {g[0]:+.2f}, luck p {g[1]:.4f}, likeness {np.corrcoef(y, y0)[0, 1]:.2f}"))
    for r, q in S.items(): [print(f"{r:14s} {n}: {x.mean():+.3%} a day after costs, Sharpe {x.mean() / x.std() * 365 ** .5:.2f}, luck p {alone(x):.4f}, {h:.0%} of the positions") for n, (x, h) in q.items()]
    for n in ("the app 0.24.0", "THE CANDIDATE", "THE CANDIDATE, 2 bps through", "search 14 without the stop"): M = ((1 + R[n]).groupby(R[n].index.strftime("%Y-%m")).prod() - 1) * 100; print(n, *[f"\n   {y}: " + " ".join(f"{v:+.0f}" for v in M[M.index.str[:4] == str(y)]) for y in sorted(set(M.index.str[:4]))])
    print(round(time.time() - t), "s")
