"""December 1-21, 2026: never looked at before. Frozen version and failed candidate side by side. Run with DATA=data/new END=2026-12-22 after fetch_days.py, panel.py, panel4h.py, hourly.py."""
import numpy as np, overlay as O, dev3 as D, engine as E
O.init(None, "2026-10-01"); P = O.G["P"]; d = P["dates"]; a = np.load("data/bybit_w0.npz")["W0"]; n = len(a) - 1; full = {s: i for i, s in enumerate(np.load("data/panel.npz", allow_pickle=True)["syms"])}; j = [full.get(s, -1) for s in P["syms"]]
print("old rows of the book: largest change", np.abs(D.W0[:n] - np.where(np.array(j) >= 0, a[:n][:, j], 0)).max(), "| coins", len(P["syms"]), "| last day", d[-1].date())
m = (d >= "2026-12-01") & (d < "2026-12-20")       # row d is held from 01:00 on d+1 to 01:00 on d+2; the last full one is the 19th
for tag, k in (("frozen", dict(cut=False)), ("candidate", dict(x=2., W=D.fin(D.W0, .34))), ("frozen, High", dict(cut=False, W=D.roll.finish(D.L, D.W0, .6, True, False), grow=1.5))):
    q, nx, g, tn = O.run(**k); y = q[m]; print(f"{tag:14s} {np.prod(1 + y) - 1:+.1%} in {m.sum()} days, worst day {y.min():+.1%}, worst fall {E.stats(y)['mdd'] if len(y) >= 20 else (np.cumprod(1 + y) / np.maximum.accumulate(np.r_[1, np.cumprod(1 + y)])[1:] - 1).min():+.1%}, November {np.prod(1 + q[(d >= '2026-11-01') & (d < '2026-12-01')]) - 1:+.1%}")
b = P["syms"].tolist().index("BTCUSDT"); print("BTC over the same days", f"{np.prod(1 + P['r'][m, b]) - 1:+.1%}")
