"""The eighth search's new ideas (PROTOCOL8.md part B): 12 rankings and one timing sleeve, from candles alone. Same code on the old years and on 2020-2026. Every row uses data up to its own day only."""
import numpy as np, pandas as pd, old as O, engine as E, signals as S
def hourly():      # hourly log returns [day, hour, coin] of the panel's coins; an hour without a trade is a gap, not a jump
    P = O.D.P; full = {s: i for i, s in enumerate(np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"])}; j = [full[s] for s in P["syms"]]; T = len(P["dates"]); c = np.asarray(np.load(f"{E.D}/h_c.npy", mmap_mode="r")[:T * 24][:, j]); l = np.log(pd.DataFrame(c).ffill(limit=6)).values.astype(np.float32); r = np.diff(l, axis=0, prepend=np.nan); return r.reshape(T, 24, -1)
def ntrades():     # number of trades a day, same columns as the panel
    P = O.D.P; z = np.load(f"{E.D}/panel.npz" if O.OLD else f"{E.D}/ntr.npz", allow_pickle=True); f = {s: i for i, s in enumerate(z["syms"])}; return z["n"][:len(P["dates"])][:, [f[s] for s in P["syms"]]]
def peers(U, win=60, k=10):      # weights of each coin's k closest coins by the correlation of what BTC does not explain
    L = O.D.L; res = S._resid(L).values; T, N = res.shape; z = np.nan_to_num(res); on = np.isfinite(res)
    for t in range(win, T):
        i = np.where(U[t] & (on[t - win + 1:t + 1].sum(0) >= win // 2))[0]
        if len(i) < 15: yield t, i, None; continue
        x = z[t - win + 1:t + 1][:, i]; x = np.clip(x / np.maximum(x.std(0), 1e-9), -4, 4); C = x.T @ x / win; np.fill_diagonal(C, -9); cut = -np.sort(-C, 1)[:, k - 1:k]; yield t, i, np.where((C >= cut) & (C > 0), C, 0)
PASSED = ("peers", "us hours", "gain", "steady turnover")      # chosen on the old years, with altbtc
def scores(only=None):
    P, L = O.D.P, O.D.L; U = np.asarray(S.universe(L, 60)); lc, vol, ret = L["lc"], L["vol"], L["ret"]; R = {}; T, N = lc.shape; q = pd.DataFrame(np.where(P["qv"] > 0, P["qv"], np.nan)); live = lc.notna(); btc = L["btc"]
    res = S._resid(L); z5, z3 = ((res.rolling(k, min_periods=k // 2 + 1).sum() / (vol * k ** .5)).values for k in (5, 3)); a, b = np.full((T, N), np.nan), np.full((T, N), np.nan)
    for t, i, W in peers(U):
        if W is None: continue
        w = W / np.maximum(W.sum(1, keepdims=True), 1e-9); g = W.sum(1) > 0; a[t, i[g]] = (w @ np.nan_to_num(z5[t, i]))[g]; b[t, i[g]] = ((w @ np.nan_to_num(z3[t, i])) - np.nan_to_num(z3[t, i]))[g]
    R["peers"], R["gap"] = a, b
    h = hourly(); us = pd.DataFrame(np.nansum(h[:, 12:20], 1)); al = pd.DataFrame(np.nansum(h, 1)); R["us hours"] = ((2 * us - al).where(live).rolling(20, min_periods=10).sum() / (vol * 20 ** .5)).values
    up, dn = (pd.DataFrame(np.nansum(np.where(s * h > 0, h, 0) ** 2, 1)).where(live).rolling(7, min_periods=4).sum() for s in (1, -1)); R["jumps"] = (-(up - dn) / (up + dn).where(up + dn > 0)).values
    paid = (P["close"] * q).rolling(60, min_periods=30).sum() / q.where(live).rolling(60, min_periods=30).sum(); R["gain"] = ((lc - np.log(paid)) / vol).values
    mult = np.array([1e6 if s.startswith("1000000") or s.startswith("1M") else 1e3 if s.startswith("1000") else 1. for s in P["syms"]]); R["unit price"] = (lc - np.log(mult)[None]).values
    n = pd.DataFrame(np.ones((T, N)) if only else ntrades().astype(float)); n = n.where(n > 0); ts, tc = np.log(q / n), np.log(n); d = lambda x: (x.rolling(5, min_periods=3).mean() - x.rolling(60, min_periods=30).mean()).values; R["trade size"], R["trade count"] = d(ts), -d(tc)
    m = ret[btc]; dv = lambda s: (lambda mk: (ret.mul(mk, axis=0).where(s * m > 0).rolling(90, min_periods=20).mean() - ret.where(s * m > 0).rolling(90, min_periods=20).mean().mul(mk.where(s * m > 0).rolling(90, min_periods=20).mean(), axis=0)).div((mk ** 2).where(s * m > 0).rolling(90, min_periods=20).mean() - mk.where(s * m > 0).rolling(90, min_periods=20).mean() ** 2, axis=0))(m); R["down beta"] = (dv(-1) - dv(1)).values
    R["correlation"] = -ret.rolling(60, min_periods=30).corr(m).values; R["long reversal"] = (-(lc.shift(60) - lc.shift(360)) / vol).values; R["steady turnover"] = -np.log(q).diff().rolling(30, min_periods=15).std().values
    return {k: np.where(np.isfinite(v), v, np.nan) for k, v in R.items() if not only or k in only}, U
def ranked(x, U): L = O.D.L; W = S.xs(L, U, pd.DataFrame(x), .4, 5, "beta"); return S.vol_target(L, W, O.V.net(L, W), .2, max_gross=10, max_w=1)
def altbtc(n=30, lbs=(10, 20, 40, 80)):      # equal-risk basket of the n most traded alts against BTC, beta-neutral, in the direction the ratio has gone
    L = O.D.L; U = np.array(S.universe(L, n, 60)); b = L["btc"]; U[:, b] = False; w = np.where(U, 1 / L["vol"].values, 0); w = np.nan_to_num(w / np.maximum(w.sum(1, keepdims=True), 1e-9)); be = (w * np.nan_to_num(L["beta"].values, nan=1.)).sum(1); B = w.copy(); B[:, b] = -be; B[w.sum(1) == 0] = 0
    r = pd.Series((np.vstack([np.zeros((1, B.shape[1])), B[:-1]]) * np.nan_to_num(L["ret"].values)).sum(1)); s = r.cumsum(); v = r.ewm(halflife=20, min_periods=10).std(); g = sum(np.tanh(s.diff(k) / (v * k ** .5) * 1.5).fillna(0) for k in lbs) / len(lbs); W = B * g.values[:, None]; return S.vol_target(L, W, O.V.net(L, W), .2, max_gross=10, max_w=5)
