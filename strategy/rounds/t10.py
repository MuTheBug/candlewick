# eighth search: a second look at dilution on data to 2024 only: windows, their mean, sides, what other signals explain. Nothing after 2024 is printed
import numpy as np, pandas as pd, old as O, newdata2 as N, engine as E, signals as S
A, B = "2021-01-01", "2024-12-31"
if __name__ == "__main__":
    W0 = np.load(f"{E.D}/bybit_w0.npz")["W0"]; O.init(W0); P, L = O.D.P, O.D.L; U = np.asarray(S.universe(L, 60)); bk = O.held(E.simulate(P, O.fin(W0), band=.2)["net"])[A:B]
    def run(tag, x, u=U, q=.4, side=0):
        W = S.xs(L, u, pd.DataFrame(np.where(np.isfinite(x), x, np.nan)), q, 5, "beta")
        if side: b = np.nan_to_num(L["beta"].values, nan=1.); W = np.where(np.sign(W) == side, W, 0); W[:, L["btc"]] -= (W * b).sum(1)
        W = S.vol_target(L, W, O.V.net(L, W), .2, max_gross=10, max_w=1 if not side else 5); s0, s1 = (E.simulate(P, W, band=.2, cost_mult=m) for m in (0., 1.)); g, c = (O.held(s["net"])[A:B] for s in (s0, s1)); fu = O.held(s1["fund"])[A:B].mean() * 365
        print(f"{tag:44s} before costs {O.sr(g):+.2f} (years {' '.join(f'{O.sr(g[str(y)]):+.1f}' for y in range(2021, 2025))}) | after {O.sr(c):+.2f} | funding {fu:+.0%} a year | turnover {s1['turn'][366:1826].mean():.2f} | with the book {np.corrcoef(c, bk)[0, 1]:+.2f}", flush=True); return x
    G = {w: N.growth(w, min(30, w)) for w in (30, 60, 90, 180, 365)}
    for w, g in G.items(): run(f"supply growth over {w} days", -g)
    rk = [S.zrank(-g, U).values for g in G.values()]; m = np.nanmean(np.stack(rk[:4]), 0); run("mean rank of 30, 60, 90, 180 days", m)
    x = S.zrank(m, U).values; F = {"momentum 30d": S.f_mom(L, 30).values, "size": N.scores(["size"])["size"], "age": np.asarray(P["age"], float), "volatility": L["vol"].values, "funding 7d": L["fs"].rolling(7, min_periods=3).mean().values, "turnover": P["adv"]}
    print("mean daily rank correlation with:", {k: round(float(np.nanmean([pd.Series(x[t]).corr(pd.Series(f[t]).where(U[t]).rank()) for t in range(400, 1826, 10)])), 2) for k, f in F.items()})
    D = np.stack([S.zrank(F[k], U).fillna(0).values for k in ("size", "age", "volatility", "turnover")], 2); res = np.full_like(x, np.nan)
    for t in range(200, 1827):
        i = np.where(np.isfinite(x[t]))[0]
        if len(i) > 15: Z = np.c_[np.ones(len(i)), D[t, i]]; res[t, i] = x[t, i] - Z @ np.linalg.lstsq(Z, x[t, i], rcond=None)[0]
    run("mean, size, age, volatility, turnover taken out", res); run("long side only, BTC hedged", m, side=1); run("short side only, BTC hedged", m, side=-1); run("mean, outer 30% only", m, q=.7); run("mean, 40 most traded", m, u=np.asarray(S.universe(L, 40)))
