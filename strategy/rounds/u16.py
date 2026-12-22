# ninth search, second approach: the herd rule as it would run (mean rank over 10, 20, 40 days, risk 1.5 - rank): luck, years, worst months, and what a delay or a cap does to it
import sys, numpy as np, pandas as pd, old as O, sleeves as Sl, trades as Tr
from rounds.t5 import sim
from rounds.u12 import B, HERE, at
from rounds.u15 import mix, scaled
if sys.argv[1] == "run":
    Sl.start("all"); W = O.fin(O.D.W0); h = mix(); d = pd.date_range(O.FIRST + pd.Timedelta(days=1), periods=len(W)); V = {"book": W, "herd": scaled(W, h), "herd, a day late": scaled(W, pd.Series(h).shift(1).fillna(.5).values), "herd, never above usual risk": W * np.minimum(1, 1.5 - h)[:, None], "herd, 5 days smoother": scaled(W, pd.Series(h).rolling(5, min_periods=1).mean().values)}
    pd.to_pickle({**{(k, c): pd.Series(sim(w, c), d) for k, w in V.items() for c in (1., 2.)}, "rank": pd.Series(h, d), "gross": pd.DataFrame({k: np.abs(w).sum(1) for k, w in V.items()}, d)}, f"{HERE}/data/u16_{'old' if O.OLD else 'new'}.pkl")
else:
    R = [pd.read_pickle(f"{HERE}/data/u16_{k}.pkl") for k in ("old", "new")]; g = lambda k, i: R[0 if i == 0 else 1][k][B[i][0]:B[i][1]]; K = [k[0] for k in R[0] if isinstance(k, tuple) and k[1] == 1.]; dd = lambda x: (lambda e: (e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min())(np.cumprod(1 + np.asarray(x)))
    for c in (1., 2.):
        y0 = pd.concat([g(("book", c), i) for i in range(4)]); print(f"costs x{c:.0f}")
        for k in K:
            X = [g((k, c), i) for i in range(4)]; y = pd.concat(X); o = []
            for nm, m in (("107 months", slice(None)), ("66 months not tuned on", (y.index < "2020-07-01") | (y.index >= "2024-01-01"))):
                a, b = y0[m], y[m]; s = a.std() / b.std(); e = np.cumprod(1 + b.values * s); q = b / b.std() - a / a.std(); N = len(q); rg = np.random.default_rng(0); r = rg.integers(0, N, (4000, N // 20 + 1)); bt = q.values[((r[:, :, None] + np.arange(20)) % N).reshape(4000, -1)[:, :N]].mean(1); o.append(f"{nm}: SR {O.sr(b):.2f} {e[-1] ** (30.4375 / N) - 1:+.1%}/mo fall {dd(b * s):.0%}" + (f" p {np.mean(bt - q.mean() >= q.mean()):.3f}" if k != "book" else ""))
            print(f"  {k:30s} " + " | ".join(f"{Tr.fmt(Tr.rep(x.values, x.index, str(x.index[0])[:10], '2027-01-01'))}" for x in X)); print(f"  {'':30s} " + " || ".join(o))
    a, b = (pd.concat([g((k, 1.), i) for i in range(4)]) for k in ("book", "herd")); print("Sharpe by year, book / herd:", " ".join(f"{y}: {O.sr(a[str(y)]):.1f}/{O.sr(b[str(y)]):.1f}" for y in range(2018, 2027))); m = pd.DataFrame({"book": a, "herd": b}).add(1).groupby(lambda t: t.strftime("%Y-%m")).prod() - 1; print("months better:", int((m.herd > m.book).sum()), "of", len(m), "| 2025-26 by month, book / herd:", " ".join(f"{k[2:]} {v.book:+.0%}/{v.herd:+.0%}" for k, v in m["2025-01":].iterrows())); print("average gross, book / herd:", [f"{g('gross', i).book.mean():.2f}/{g('gross', i).herd.mean():.2f}" for i in range(4)])
