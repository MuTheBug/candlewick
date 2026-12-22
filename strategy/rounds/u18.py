# ninth search, second approach: all nine market signals at once, each with the sign written before looking, none dropped. Risk = 0.5 + the rank of their mean in its own last 365 days
import sys, numpy as np, pandas as pd, old as O, sleeves as Sl, loop as K, trades as Tr
from rounds.t5 import sim
from rounds.u12 import B, HERE, SIGN, at, states
from rounds.u15 import mix, slope
def allnine(X): s = pd.DataFrame({k: (X[k] if g > 0 else 1 - X[k]) for k, g in SIGN.items() if k in X}); return s.mean(axis=1).where(s.notna().sum(axis=1) >= 4).rolling(365, min_periods=90).rank(pct=True).fillna(.5).values
def risk(W, s): w = W * s[:, None]; return w * np.minimum(1, 3 / np.maximum(np.abs(w).sum(1, keepdims=True), 1e-9))
if sys.argv[1] == "run":
    Sl.start("all"); W = O.fin(O.D.W0); b = sim(W); X = states(b); a, h = allnine(X), mix(); d = pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=len(W)); V = {"all nine": .5 + a, "all nine, never above usual risk": np.minimum(1, .5 + a), "herd and all nine, half each": .5 + (a + 1 - h) / 2}
    pd.to_pickle({**{("book", c): pd.Series(sim(W, c), d) for c in (1., 2.)}, **{(k, c): pd.Series(sim(risk(W, s), c), d) for k, s in V.items() for c in (1., 2.)}, "rank": pd.Series(a, d)}, f"{HERE}/data/u18_{'old' if O.OLD else 'new'}.pkl")
elif sys.argv[1] == "show":
    R = [pd.read_pickle(f"{HERE}/data/u18_{k}.pkl") for k in ("old", "new")]; g = lambda k, i: R[0 if i == 0 else 1][k][B[i][0]:B[i][1]]; print("thirds of the nine together, and t:", " | ".join((lambda r: f"{r[1]} t {r[0]:+.1f}")(slope(g(("book", 1.), i), g("rank", i), *B[i])) for i in range(4)))
    for c in (1., 2.):
        y0 = pd.concat([g(("book", c), i) for i in range(4)])
        for k in [q[0] for q in R[0] if isinstance(q, tuple) and q[1] == c]:
            X = [g((k, c), i) for i in range(4)]; y = pd.concat(X); o = []; f = [-(lambda e: (e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min())(np.cumprod(1 + g(("book", c), i).values)) for i in range(4)]
            for m in (slice(None), (y.index < "2020-07-01") | (y.index >= "2024-01-01")): a, b = y0[m], y[m]; q = b / b.std() - a / a.std(); N = len(q); rg = np.random.default_rng(0); r = rg.integers(0, N, (4000, N // 20 + 1)); bt = q.values[((r[:, :, None] + np.arange(20)) % N).reshape(4000, -1)[:, :N]].mean(1); o.append(f"SR {O.sr(b):.2f}" + (f" p {np.mean(bt - q.mean() >= q.mean()):.3f}" if k != "book" else ""))
            print(f"x{c:.0f} {k:34s} " + " | ".join(f"SR {O.sr(x):.2f} {(1 + x).prod() ** (30.4375 / len(x)) - 1:+.1%}, same fall {at(x, q):+.1%}" for x, q in zip(X, f)) + " || 107 months, 66 months: " + ", ".join(o))
else:      # White's check over every variant of all searches, the ninth's added
    base = pd.read_pickle(f"{HERE}/data/u16_new.pkl")["book", 1.].values
    for f in ("u7", "u12", "u14", "u16", "u18"):
        q = pd.read_pickle(f"{HERE}/data/{f}_new.pkl"); q = {tuple(k.rsplit("|", 1)): q[k] for k in q} if f == "u7" else q
        for k, v in q.items():
            if isinstance(k, tuple) and str(k[1]) in ("1", "1.0") and k[0] != "book": K.save(f"{k[0]} ({f}, 9th)", np.asarray(v))
    K.check(base)
