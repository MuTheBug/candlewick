"""The eighth search's signals from data never used before (PROTOCOL8.md part D): order book depth, lira turnover, spot openings, steadiness of funding, dated futures. Known at 00:00 UTC of the day they are used."""
import glob, re, numpy as np, pandas as pd, old as O, engine as E, signals as S
def depth():      # day x coin x 10 levels: mean USDT resting within -5..-1, +1..+5 %
    P = O.D.P; ix = {s: i for i, s in enumerate(P["syms"])}; di = pd.DatetimeIndex(P["dates"]); T, N = P["close"].shape; Q = np.full((T, N, 10), np.nan)
    for f in sorted(glob.glob(f"{E.D}/depth/*.npz")):
        z = np.load(f); r = di.get_indexer(pd.to_datetime(z["date"])); c = np.array([ix.get(s, -1) for s in z["sym"]]); m = (r >= 0) & (c >= 0); v = np.nanmean(z["v"][m], 1); Q[r[m], c[m]] = v
    return Q
def lira():       # share of a coin's spot turnover that is against the lira, 30 days
    P = O.D.P; z = np.load(f"{E.D}/try_qv.npz", allow_pickle=True); nm = list(z["names"]); T = len(P["dates"]); usd = pd.Series(z["close"][:, nm.index("USDTTRY")]).ffill().values[:T, None]; q = pd.DataFrame(z["qv"][:T] / usd).rolling(30, min_periods=1).sum().values; f = {s[:-3]: i for i, s in enumerate(nm)}
    s = np.load(f"{E.D}/spot_qv.npz", allow_pickle=True); g = {k: i for i, k in enumerate(s["syms"])}; sp = pd.DataFrame(s["qv"][:T][:, [g[k] for k in P["syms"]]].astype(float)).rolling(30, min_periods=15).sum().values; base = [re.sub(r"^(1000000|1000|1M)(?=[A-Z])", "", k)[:-4] for k in P["syms"]]
    t = np.stack([np.nan_to_num(q[:, f[b]]) if b in f else np.zeros(T) for b in base], 1); return np.where(sp > 0, t / (t + sp), np.nan)
def spot_age():   # days since a coin's spot market opened, only where the perp was there first (else NaN)
    P = O.D.P; T = len(P["dates"]); s = np.load(f"{E.D}/spot_qv.npz", allow_pickle=True); g = {k: i for i, k in enumerate(s["syms"])}; on = s["qv"][:T][:, [g[k] for k in P["syms"]]] > 0; pf = np.where(np.isfinite(P["close"]).any(0), np.isfinite(P["close"]).argmax(0), 10 ** 6); sf = np.where(on.any(0), on.argmax(0), 10 ** 6); a = np.arange(T)[:, None] - sf[None]
    return np.where((sf > pf + 5)[None] & (a >= 0), a, np.nan)
def premium(c):   # yearly premium of the nearest dated future with 20 days or more to go, over the perp
    P = O.D.P; di = pd.DatetimeIndex(P["dates"]); z = np.load(f"{E.D}/dated.npz", allow_pickle=True); px = P["close"][:, list(P["syms"]).index(c + "USDT")]; best = np.full(len(di), np.nan); bd = np.full(len(di), 1e9)
    for i, s in enumerate(z["names"]):
        m = re.fullmatch(rf"{c}USDT?_(\d{{6}})", s)
        if not m: continue
        d = (pd.Timestamp("20" + m[1]) - di).days.values; v = z["close"][:len(di), i]; ok = np.isfinite(v) & (d >= 20) & (d < bd); best[ok] = ((v / px - 1) * 365 / d)[ok]; bd[ok] = d[ok]
    return best
def sleeves():
    P, L = O.D.P, O.D.L; U = np.asarray(S.universe(L, 60)); U4 = np.asarray(S.universe(L, 40)); r = lambda x, n, k=1: pd.DataFrame(x).rolling(n, min_periods=k).mean().values; X = {}; Q = depth(); b, a = Q[:, :, 3], Q[:, :, 6]; tot = b + a      # within 2%
    X["book imbalance"] = r((b - a) / tot, 3); X["deep book"] = np.log(r(tot, 3) / np.where(P["adv"] > 0, P["adv"], np.nan)); X["book filling up"] = np.log(r(tot, 3) / r(tot, 30, 15)); X["lira share"] = -lira(); X["steady funding"] = -L["fs"].rolling(30, min_periods=15).std().values
    def rk(x, u): W = S.xs(L, u, pd.DataFrame(np.where(np.isfinite(x), x, np.nan)), .4, 5, "beta"); return S.vol_target(L, W, O.V.net(L, W), .2, max_gross=10, max_w=1)
    R = {k: rk(v, U4 if "book" in k else U) for k, v in X.items()}; g = spot_age(); ev = U & (g <= 30); iv = np.where(U, 1 / L["vol"].values, 0); iv = np.nan_to_num(iv); n = ev.sum(1, keepdims=True); s = np.where(ev, iv, 0); s = s / np.maximum(s.sum(1, keepdims=True), 1e-9) * np.minimum(.5, .1 * n); l = np.where(U & ~ev, iv, 0); l = l / np.maximum(l.sum(1, keepdims=True), 1e-9); be = np.nan_to_num(L["beta"].values, nan=1.); W = l * ((s * be).sum(1) / np.maximum((l * be).sum(1), 1e-9))[:, None] - s
    R["new on spot"] = S.vol_target(L, W, O.V.net(L, W), .2, max_gross=10, max_w=1); p = pd.DataFrame({c: premium(c) for c in ("BTC", "ETH")}); k = -(2 * p.rolling(5, min_periods=1).mean().rolling(365, min_periods=120).rank(pct=True) - 1); W = np.zeros_like(P["close"])
    for c, i in (("BTC", L["btc"]), ("ETH", L["eth"])): W[:, i] = np.nan_to_num(k[c].values) / L["vol"].values[:, i]
    R["dated futures premium"] = S.vol_target(L, W, O.V.net(L, W), .2, max_gross=10, max_w=5); info = dict(depth=(np.isfinite(b) & U).sum(1), lira=((X["lira share"] < 0) & U).sum(1), events=ev.sum(1), premium=p.notna().sum(1).values); return R, info
