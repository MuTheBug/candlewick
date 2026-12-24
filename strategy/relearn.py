"""Tenth search: a model fitted again and again on the recent past (boosted trees on ~50 hourly inputs), trading the time after it. Rows: (hour, coin) in the universe, every STEP hours.
usage: relearn.py matrix END   -> data/relearn_<END>.npz"""
import sys, time, numpy as np, pandas as pd, tails as TL
np.seterr(all="ignore"); STEP = 4; D = TL.D; HS = (8, 12, 24, 48, 72)
def inputs(G, pr, s):      # G: hourly arrays after tails.base, pr: the 4-hour premium on the same clock, s: the hours wanted -> table, names, hour and coin of each row, beta
    U, r, v, m, lc = G["U"], G["r"], G["vol"], G["m"], G["lc"]; n = len(m); ti, ci = np.nonzero(U[s]); hi_ = s[ti]; F = {}; M = np.where(U, 1, 0).sum(1); put = lambda k, x: F.__setitem__(k, np.asarray(x, np.float32)[hi_, ci] if np.ndim(x) == 2 else np.asarray(x, np.float32)[hi_])
    lag = lambda x, k: np.concatenate([np.repeat(x[:1], k, 0), x[:-k]]); cr = np.vstack([np.zeros((1, r.shape[1])), np.cumsum(np.nan_to_num(r), 0, dtype=np.float64)]); cm = np.r_[0, np.cumsum(m, dtype=np.float64)]; live = np.isfinite(r); mv = np.sqrt(pd.Series(m ** 2).ewm(halflife=240, min_periods=72).mean()).values
    def total(c, k): o = np.full(c[1:].shape, np.nan); o[k - 1:] = c[k:] - c[:-k]; return o
    for k in (1, 4, 12, 24, 72, 168, 336, 720, 1440): x = total(cr, k); x[lag(live, k - 1) == 0 if k > 1 else ~live] = np.nan; q = total(cm, k); put(f"move {k}h", x / (lag(v, k) * k ** .5)); (put(f"own {k}h", (x - q[:, None]) / (lag(v, k) * k ** .5)) if k in (4, 24, 72, 168, 720) else None); (put(f"market {k}h", q / (np.maximum(mv, 1e-4) * k ** .5)) if k in (4, 24, 168, 720) else None)
    vp, lp = lag(v, 1), lag(lc, 1); a = (np.log(G["l"]) - lp) / vp; b = (np.log(G["h"]) - lp) / vp; put("low", a); put("high", b); z = r / vp; put("worst hour of 24", TL.roll(z, 24, "min")); put("best hour of 24", TL.roll(z, 24, "max"))
    q = G["qv"]; w = {k: np.log(TL.roll(q, k, "mean") + 1) for k in (1, 4, 24, 168, 720, 1440)}
    for x, y in ((1, 168), (4, 168), (24, 720), (168, 1440)): put(f"turnover {x}h/{y}h", w[x] - w[y])
    f = np.vstack([np.zeros((1, r.shape[1])), np.cumsum(G["fund"], 0)]); fs = {k: total(f, k) / k * 24 for k in (24, 168, 720)}; [put(f"funding {k}h", x) for k, x in fs.items()]; put("funding 24h less 168h", fs[24] - fs[168])
    p1 = np.repeat(pr, 4, 0); p1 = np.vstack([np.full((3, p1.shape[1]), np.nan, np.float32), p1])[:n]; put("premium 4h", p1); put("premium 24h", np.repeat(TL.roll(pr, 6, "mean"), 4, 0)[np.maximum(np.arange(n) - 3, 0)])
    for k in (24, 168, 720, 2160): lo, hi = TL.roll(G["l"], k, "min"), TL.roll(G["h"], k, "max"); put(f"place in range {k}h", (G["c"] - lo) / (hi - lo))
    vs = {k: np.sqrt(TL.roll(np.clip(r, -.2, .2) ** 2, k, "mean")) for k in (24, 168, 1440)}; put("volatility 24h/usual", np.log(vs[24] / v)); put("volatility 168h/1440h", np.log(vs[168] / vs[1440])); put("volatility", np.log(v)); put("turnover", np.log(G["adv"])); put("age", np.log(G["age"]))
    x = pd.DataFrame(r); mm = pd.Series(m); be = (x.mul(mm, axis=0).ewm(halflife=720, min_periods=240).mean().div((mm ** 2).ewm(halflife=720, min_periods=240).mean(), axis=0)).clip(0, 3).values; put("beta", be); put("share of own movement", np.sqrt(TL.roll((r - be * m[:, None]) ** 2, 720, "mean") / TL.roll(r ** 2, 720, "mean")))
    for k in (336, 720): put(f"steadiness {k}h", total(cr, k) / TL.roll(np.abs(r), k))
    c = (2 * G["c"] - G["h"] - G["l"]) / (G["h"] - G["l"]); put("closes high 120h", TL.roll(c, 120, "mean")); zz = np.where(U, np.clip(z, -5, 5), np.nan); h = pd.Series(np.nanmean(zz, 1) ** 2).rolling(480, min_periods=100).mean() / pd.Series(np.nanmean(zz ** 2, 1)).rolling(480, min_periods=100).mean(); put("herd", h.values); put("market volatility", np.log(np.sqrt(pd.Series(m ** 2).rolling(24).mean()).values / mv)); up = np.where(U, total(cr, 720) > 0, np.nan); put("share rising 720h", np.nanmean(up, 1))
    t = pd.DatetimeIndex(G["t"]); put("hour", t.hour.values.astype(float)); put("weekday", t.weekday.values.astype(float)); return np.stack(list(F.values()), 1), list(F), hi_, ci, be
def premium(G):
    if "prem4" in G: return G["prem4"]      # the app's window brings its own (appengine3.py)
    pr = np.load(f"{D}/prem4.npy", mmap_mode="r"); ix = {s_: i for i, s_ in enumerate(np.load(f"{D}/panel.npz", allow_pickle=True)["syms"])}; return np.asarray(pr[: len(G["c"]) // 4][:, [ix[y] for y in G["syms"]]], np.float32)
def matrix(end):
    G = TL.base(TL.load(end)); n = len(G["m"]); X, names, hi_, ci, be = inputs(G, premium(G), np.arange(n)[STEP - 1::STEP]); Y = {}; U, v = G["U"], G["vol"]
    for H in HS:
        for late in (1,):
            y = TL.ahead(G, H, late); mk = np.nanmean(np.where(U, y, np.nan), 1); Y[f"y{H}_{late}"] = (y - np.nan_to_num(be, nan=1.) * mk[:, None])[hi_, ci].astype(np.float32)
    np.savez(f"{D}/relearn_{end}.npz", X=X, names=np.array(names), ti=hi_.astype(np.int32), ci=ci.astype(np.int32), syms=G["syms"], vol=v[hi_, ci], cost=G["cost"][hi_, ci], n=n, **Y); return X.shape
def zr(x, ti):      # rank within the hour, -1 .. 1
    g = pd.Series(x).groupby(ti); return ((g.rank() - .5) / g.transform("count") * 2 - 1).values
P0 = dict(objective="regression", learning_rate=.05, num_leaves=31, min_data_in_leaf=2000, feature_fraction=.5, bagging_fraction=.5, bagging_freq=1, lambda_l2=10., max_bin=63, verbose=-1, seed=1, num_threads=4)
def walk(Z, H, first, last, back=None, every=3, trees=200, late=0, par={}, cols=None):      # predictions for each row, made by a model that saw only outcomes finished before its first hour; back: months of past used
    import lightgbm as lgb
    X, ti, y = Z["X"] if cols is None else Z["X"][:, cols], Z["ti"], np.clip(Z[f"y{H}_{late}"] / (Z["vol"] * H ** .5), -4, 4); t0 = TL.T0; out = np.full(len(ti), np.nan, np.float32); hr = lambda d: int((d - t0).total_seconds() // 3600) - 1; days = pd.date_range(first, last, freq=f"{every}MS"); days = days[days < pd.Timestamp(last)]
    for d in days:
        s, e = hr(d), hr(min(d + pd.DateOffset(months=every), pd.Timestamp(last))); a = 0 if back is None else hr(d - pd.DateOffset(months=back)); tr = np.where((ti < s - H - 1) & (ti >= a) & np.isfinite(y))[0]; te = np.where((ti >= s) & (ti < e))[0]
        if len(te) and len(tr) > 2e4: b = lgb.train({**P0, **par}, lgb.Dataset(X[tr], y[tr], free_raw_data=True), trees); out[te] = b.predict(X[te])
    return out
if __name__ == "__main__": t = time.time(); print(matrix(sys.argv[2]), round(time.time() - t), "s")
