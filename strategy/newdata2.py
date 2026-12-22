"""The eighth search's second batch (PROTOCOL8.md): circulating supply, on-chain users, MVRV, spot buyers, other exchanges' prices, coin-margined funding, two timing ideas. Same code on the old years where the data exists.
Coin Metrics' numbers are used one day late."""
import glob, os, re, numpy as np, pandas as pd, old as O, engine as E, signals as S
OLDIDEAS = ("users growing", "cheap per user", "MVRV", "spot buyers", "dollar premium", "exchange flows"); LATER = ("dilution", "turnover for its size", "size", "other exchanges pay more", "coin-margined funding")
def _cols(z, key, names="syms"): P = O.D.P; f = {s: i for i, s in enumerate(z[names])}; T = len(P["dates"]); x = z[key][:T]; return np.stack([x[:, f[s]] if s in f else np.full(T, np.nan) for s in P["syms"]], 1).astype(float)
def _cm(key): z = np.load(f"{E.D}/cm.npz"); T = len(O.D.P["dates"]); return pd.DataFrame(z[key][:T]).shift(1)
def supply(): P = O.D.P; z = np.load(f"{E.D}/cm.npz"); s = pd.DataFrame(z["est"][:len(P["dates"])] / P["close"]); return s.where(s > 0).rolling(5, min_periods=3).median().shift(1)
def growth(win=90, least=30):      # circulating supply: growth a day over `win` days, or since the first day known
    l = np.log(supply()); T = len(l); t = np.arange(T)[:, None]; v = l.values; first = np.where(np.isfinite(v).any(0), np.isfinite(v).argmax(0), 10 ** 6)[None]; a = np.maximum(t - win, first); ok = (t - a >= least) & (a < T); ff = l.ffill(limit=10).values; g = np.where(ok, (ff - np.take_along_axis(ff, np.minimum(a, T - 1), 0)) / np.maximum(t - a, 1), np.nan); return np.where(np.isfinite(ff), g, np.nan)
def stable():     # how dear USDT is against the other dollars, daily mean of the hours
    z = np.load(os.path.join(os.path.dirname(os.path.abspath(__file__)), "data", "stable.npz")); d = pd.date_range("2017-08-18", periods=len(z["USDCUSDT"]) // 24); x = np.stack([-np.log(z[k].astype(float)) for k in ("USDCUSDT", "TUSDUSDT", "PAXUSDT", "BUSDUSDT")], 1); x = np.where(np.abs(x) < .05, x, np.nan); m = pd.Series(np.nanmean(np.nanmedian(x, 1)[:len(d) * 24].reshape(-1, 24), 1), d); return m.reindex(pd.DatetimeIndex(O.D.P["dates"])).values
def otherex():    # index price against Binance spot, mean of the day's hours
    P = O.D.P; T = len(P["dates"]); X = np.full((T, len(P["syms"])), np.nan); ix = {s: i for i, s in enumerate(P["syms"])}
    for f in sorted(glob.glob(f"{E.D}/index/*.npz")):
        z = np.load(f); r = np.log(z["idx"][:T * 24].astype(float) / z["spot"][:T * 24]); sc = np.round(np.nanmedian(r, 0) / np.log(10)) * np.log(10); r = r - sc; r = np.where(np.abs(r) < .05, r, np.nan); d = np.nanmean(r.reshape(T, 24, -1), 1); X[:, [ix[s] for s in z["syms"]]] = d
    return X
def cmfund():     # funding of the coin-margined perp, summed over the day
    P = O.D.P; z = np.load(f"{E.D}/cmfund.npz", allow_pickle=True); f = {s: i for i, s in enumerate(z["names"])}; T = len(P["dates"]); return np.stack([z["rate"][:T, f[s[:-4] + "USD_PERP"]] if s[:-4] + "USD_PERP" in f else np.full(T, np.nan) for s in P["syms"]], 1)
def scores(names):
    P, L = O.D.P, O.D.L; R = {}; lg = lambda x: np.log(x.where(x > 0))
    for k in names:
        if k == "dilution": R[k] = -growth()
        elif k in ("size", "turnover for its size"): c = lg(_cm("cap")).ffill(limit=5); R[k] = (c if k == "size" else c - np.log(pd.DataFrame(np.where(P["adv"] > 0, P["adv"], np.nan)))).values
        elif k == "users growing": a = _cm("addr"); R[k] = (lg(a.rolling(14, min_periods=7).mean()) - lg(a.rolling(90, min_periods=45).mean())).values
        elif k == "cheap per user": v = lg(_cm("cap")) - lg(_cm("addr").rolling(30, min_periods=15).mean()); R[k] = (-(v - v.rolling(365, min_periods=120).mean()) / v.rolling(365, min_periods=120).std()).values
        elif k == "MVRV": R[k] = lg(_cm("mvrv")).values
        elif k == "spot buyers":
            q, b = (P["qv"], P["tbqv"]) if O.OLD else (lambda z: (_cols(z, "qv"), _cols(z, "tb")))(np.load(f"{E.D}/spot_qv.npz", allow_pickle=True)); q, b = pd.DataFrame(q), pd.DataFrame(b); s = q.rolling(5, min_periods=3).sum(); R[k] = (b.rolling(5, min_periods=3).sum() / s.where(s > 0)).values
        elif k == "other exchanges pay more": x = pd.DataFrame(otherex()); R[k] = (x.rolling(3, min_periods=2).mean() - x.rolling(30, min_periods=15).mean()).values
        elif k == "coin-margined funding": R[k] = (pd.DataFrame(cmfund()) - L["fs"]).rolling(7, min_periods=4).mean().values
    return R
def timing(k):
    P, L = O.D.P, O.D.L; W = np.zeros_like(P["close"])
    if k == "dollar premium": x = pd.Series(stable()); z = np.tanh(((x.rolling(3, min_periods=1).mean() - x.rolling(90, min_periods=45).mean()) / x.rolling(90, min_periods=45).std())).fillna(0).values; p = {L["btc"]: z, L["eth"]: z}
    else: f = _cm("flow").rolling(7, min_periods=5).sum(); r = (2 * f.rolling(365, min_periods=120).rank(pct=True) - 1).fillna(0).values; p = {L["btc"]: r[:, 0], L["eth"]: r[:, 1]}
    for i, v in p.items(): W[:, i] = v / L["vol"].values[:, i]
    return S.vol_target(L, np.nan_to_num(W), O.V.net(L, np.nan_to_num(W)), .2, max_gross=10, max_w=5)
def sleeve(k, x=None):
    if k in ("dollar premium", "exchange flows"): return timing(k)
    L = O.D.L; U = np.asarray(S.universe(L, 60)); W = S.xs(L, U, pd.DataFrame(np.where(np.isfinite(x), x, np.nan)), .4, 5, "beta"); return S.vol_target(L, W, O.V.net(L, W), .2, max_gross=10, max_w=1)
