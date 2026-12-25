# eighteenth search (PROTOCOL18.md), a first look, nothing chosen: what do the app's models (fitted on coins alone, each month's own) say about the perps on stocks, gold and oil? Everything from 1 September 2026 on is cut off here: it stays unseen for a real test
# usage: UNI=small DATA=data/new END=2026-12-22 d2.py
import os; os.environ["UNI"] = "small"
import numpy as np, pandas as pd, time, engine as E
S = np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]; E.NOT_CRYPTO = set(S) - set(E.NOT_CRYPTO) - {"BTCUSDT", "ETHUSDT"}      # tails.load then keeps these perps and the two coins the readings need
import tails as TL, relearn as RL, learn3 as L3, second_fit as SF, appengine3 as A, rounds.w4 as W4, rounds.c1 as C1
t0 = time.time(); END = "2026-09-01"; G = TL.load(END, 600, 14, 1e6); two = np.isin(G["syms"], ["BTCUSDT", "ETHUSDT"]); G["U"] = G["U"] & ~two; W = A.window(G, RL.premium(G), tuple(np.full(G["c"].shape, np.nan, np.float32) for _ in range(2)), G["n"] - 1, 240, keep=G["U"].any(0) | two); print("perps", (~np.isin(W["syms"], ["BTCUSDT", "ETHUSDT"])).sum(), "first hour", W["t"][0], "last", W["t"][-1], round(time.time() - t0), "s", flush=True)
at = lambda d: int(np.searchsorted(W["t"], pd.Timestamp(d))); s = np.arange(at("2026-04-01"), W["n"]); X, names, hr, ci = A.readings(W, s); Y = A.outcomes(W, X, names, hr, ci); X = X.astype(np.float32); p = np.full((W["n"], len(W["syms"])), np.nan); print("readings", X.shape, round(time.time() - t0), "s", flush=True)
for m in pd.date_range("2026-04-01", END, freq="MS")[:-1]:
    F = C1.models(str(m.date())); w = np.array([(24 / h) ** .5 / len(L3.OUT) * .5 / len(F["nets"]) * z for h, z in zip(L3.OUT, F["sd"])]); k = (hr >= at(m)) & (hr < at(m + pd.DateOffset(months=1))); x = X[k]; P = np.zeros(len(x))
    for sc, h, M in F["models"]:
        v = np.zeros((len(M), 256))
        for q, (_, lv) in enumerate(M): v[q, :len(lv)] = lv
        P += (sc if h else 1.) * C1.total(C1.speaks(M, x), v) if h else sc * C1.total(C1.speaks(M, x), v)
    q = C1.A13_seen(F, x, hr[k]); P += sum(L3.net(n, q)[0] @ w for n in F["nets"]); p[hr[k], ci[k]] = P
print("forecasts", round(time.time() - t0), "s", flush=True)
f = p[hr, ci]; mon = pd.DatetimeIndex(W["t"]).to_period("M")[hr]
for h in (8, 12, 24):
    d = pd.DataFrame(dict(t=hr, f=f, y=Y[h], m=mon)).dropna(); d["a"] = d.groupby("t").f.rank(pct=True); d["b"] = d.groupby("t").y.rank(pct=True); n = d.groupby("t").f.transform("size"); d = d[n >= 10]; r = d.groupby("t").apply(lambda g: g.a.corr(g.b)); day = r.groupby(r.index // 48).mean(); per = pd.DatetimeIndex(W["t"]).to_period("M")[r.index]
    print(f"next {h}h: rank correlation {r.mean():+.3f} (t {day.mean() / day.std() * len(day) ** .5:.1f} over {len(day)} two-day stretches); by month", {str(k): round(v, 3) for k, v in r.groupby(per).mean().items()}, "perps an hour", round(n.mean()), flush=True)
back = (pd.Timestamp(END) - pd.Timestamp("2026-04-01")).days - 1; D = A.decide(W, p, np.zeros_like(p), back=back); w, g = np.nan_to_num(D["path"]), D["side"]; m = len(w); r, pay, cost, t = (g[k][3:3 + m] if k != "cost" else g[k][3:3 + m] for k in ("r", "pay", "cost", "t"))
for name, late, c in (("limit orders as with coins, 6 bps", 0, 6e-4), ("the same, held from an hour later", 1, 6e-4), ("at market with slippage", 0, None), ("no costs", 0, 0.), ("no costs, an hour later", 1, 0.)):
    u = np.vstack([np.zeros((late, w.shape[1])), w[:m - late]]); tr = np.abs(np.diff(u, axis=0, prepend=0.)); x = (u * (r - pay)).sum(1) - (tr * (cost if c is None else c)).sum(1); x = pd.Series(x, pd.DatetimeIndex(t)); d = x.resample("D").sum(); print(f"{name:40s} {d.mean():+.3%} a day, Sharpe {d.mean() / d.std() * 365 ** .5:5.2f}, held {np.abs(u).sum(1).mean():.2f}x, traded {tr.sum(1).mean() * 24:.2f}x a day; by month", {str(k): f"{v:+.1%}" for k, v in x.groupby(x.index.to_period('M')).sum().items()}, flush=True)
print(round(time.time() - t0), "s")
