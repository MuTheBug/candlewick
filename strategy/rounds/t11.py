# eighth search: the app's strategy on the old years, looked at closely (DATA=data/old0)
import numpy as np, pandas as pd, old as O, engine as E, trades as Tr
if __name__ == "__main__":
    W0 = np.load(f"{E.D}/bybit_w0.npz")["W0"]; O.init(W0); P = O.D.P; W = O.fin(W0); s = E.simulate(P, W, band=.2); x = O.held(s["net"])["2017-12-01":"2020-06-30"]; m = (1 + x).groupby([x.index.year, x.index.month]).prod() - 1
    for y in (2017, 2018, 2019, 2020): print(y, " ".join(f"{100 * v:+.0f}%" for v in m[y].values), "| year", f"{100 * ((1 + m[y]).prod() - 1):+.0f}%")
    c = pd.DataFrame(P["close"]).ffill().pct_change().fillna(0).values; U = np.asarray(O.S.universe(O.D.L, 60)); h = lambda v: O.held(np.r_[v[1:], 0.])["2017-12-01":"2020-06-30"]; b = h(c[:, P["btc"]]); u = np.vstack([np.zeros((1, U.shape[1]), bool), U[:-1]]); a = h((np.where(u, c, 0)).sum(1) / np.maximum(u.sum(1), 1))
    for t, v in (("the strategy", x), ("holding BTC", b), ("holding the liquid coins equally", a)): print(f"{t:34s}", Tr.fmt(Tr.rep(v.values, v.index, "2017-12-01", "2020-07-01")))
    H = s["W"]; r = P["r"]; k = (E.FEE + P["slip"]); L, S_ = (O.held((np.where(q, H, 0) * r).sum(1))["2017-12-01":"2020-06-30"] for q in (H > 0, H < 0)); print(f"price profit a year (sum of days): longs {L.mean() * 365:+.0%}, shorts {S_.mean() * 365:+.0%}; costs {O.held(s['cost'])['2017-12-01':'2020-06-30'].mean() * 365:.0%}; held on average {np.abs(H[110:1047]).sum(1).mean():.2f}x, net {H[110:1047].sum(1).mean():+.2f}x, coins {(H[110:1047] != 0).sum(1).mean():.0f}")
    print("correlation with BTC", round(float(np.corrcoef(x, b)[0, 1]), 2), "| best 5 days", [f"{v:+.0%}" for v in np.sort(x.values)[-5:]], "worst 5", [f"{v:+.0%}" for v in np.sort(x.values)[:5]])
    for t, f in (("costs x3", dict(cost_mult=3.)), ): O.line(t, E.simulate(P, W, band=.2, **f)["net"])
    rg = np.random.default_rng(0)
    for i in range(3): O.line(f"15% of the coins missing, draw {i + 1}", E.simulate(P, np.where(rg.random(W.shape[1]) < .15, 0, W), band=.2)["net"])
    lo = E.simulate(P, np.where(W > 0, W, 0), band=.2)["net"]; O.line("only its longs (possible then)", lo); big = P["adv"] >= 5e7; O.line("only coins above $5M a day", E.simulate(P, np.where(big, W, 0), band=.2)["net"])
