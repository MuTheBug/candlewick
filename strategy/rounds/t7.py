# eighth search: is "resting sellers" real on data to 2024? Levels, windows, what recent returns explain, how long it lasts, halves of years. Nothing after 2024 is printed
import numpy as np, pandas as pd, old as O, newdata as N, engine as E, signals as S
if __name__ == "__main__":
    O.init(np.load(f"{E.D}/bybit_w0.npz")["W0"]); P, L = O.D.P, O.D.L; U = np.asarray(S.universe(L, 40)); Q = N.depth(); bk = O.held(E.simulate(P, O.fin(O.D.W0), band=.2)["net"])["2023-02-01":"2024-12-31"]; lc, vol = L["lc"], L["vol"]
    def run(x, tag, sm=5, q=.4):
        W = S.xs(L, U, pd.DataFrame(np.where(np.isfinite(x), x, np.nan)), q, sm, "beta"); W = S.vol_target(L, W, O.V.net(L, W), .2, max_gross=10, max_w=1); a, s = (E.simulate(P, W, band=.2, cost_mult=m) for m in (0., 1.)); g, c = (O.held(z["net"])["2023-02-01":"2024-12-31"] for z in (a, s)); h = [O.sr(c[u:v]) for u, v in (("2023-02-01", "2023-06-30"), ("2023-07-01", "2023-12-31"), ("2024-01-01", "2024-06-30"), ("2024-07-01", "2024-12-31"))]
        print(f"{tag:46s} before costs {O.sr(g):+.2f} | after {O.sr(c):+.2f} | half-years {' '.join(f'{v:+.1f}' for v in h)} | turnover {s['turn'][1140:1800].mean():.2f} | with the book {np.corrcoef(c, bk)[0, 1]:+.2f}", flush=True); return W
    imb = lambda k: (Q[:, :, 4 + k] - Q[:, :, 5 - k]) / (Q[:, :, 4 + k] + Q[:, :, 5 - k]); r = lambda x, n: pd.DataFrame(x).rolling(n, min_periods=1).mean().values      # sellers minus buyers within k %
    for k in (1, 2, 3, 4, 5): run(r(imb(k), 3), f"within {k}%, 3 days")
    for n in (1, 5, 10, 20): run(r(imb(2), n), f"within 2%, {n} days")
    for sm, q in ((1, .4), (10, .4), (5, 0.), (5, .7)): run(r(imb(2), 3), f"within 2%, 3 days, smoothing {sm}, middle {q:.0%} left out", sm, q)
    x = S.zrank(r(imb(2), 3), U).values; F = [S.zrank((lc.diff(d) / (vol * d ** .5)).values, U).fillna(0).values for d in (1, 3, 7, 30)] + [S.zrank(vol.values, U).fillna(0).values]; print("mean daily rank correlation with returns over 1, 3, 7, 30 days, and volatility:", [round(float(np.nanmean([pd.Series(x[t]).corr(pd.Series(f[t])) for t in range(1130, 1826, 5)])), 2) for f in F]); res = np.full_like(x, np.nan)
    for t in range(1100, 1827):
        i = np.where(np.isfinite(x[t]))[0]
        if len(i) > 15: A = np.stack([np.ones(len(i))] + [f[t, i] for f in F], 1); res[t, i] = x[t, i] - A @ np.linalg.lstsq(A, x[t, i], rcond=None)[0]
    run(res, "within 2%, 3 days, recent returns and vol taken out"); run(F[0], "only the 1-day return ranked"); run(F[1], "only the 3-day return ranked"); own = r(imb(2), 3) - pd.DataFrame(imb(2)).rolling(30, min_periods=15).mean().values; run(own, "against the coin's own 30 days"); run(pd.DataFrame(imb(2)).rolling(30, min_periods=15).mean().values, "the coin's own 30-day mean")
    z = np.nan_to_num(S.zrank(r(imb(2), 3), U).values); rr = np.nan_to_num(P["r"]) - np.nan_to_num(L["beta"].values, nan=1.) * np.nan_to_num(P["r"][:, L["btc"]])[:, None]; print("mean return of the rank on each following day, bp per unit:", [round(float(np.mean([(z[t] * rr[t + d]).sum() / max(np.abs(z[t]).sum(), 1) * 1e4 for t in range(1130, 1826 - d)])), 1) for d in range(0, 8)])
