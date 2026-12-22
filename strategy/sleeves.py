"""The ninth search's pool (PROTOCOL9.md): 81 sleeves in 8 families, each a daily book of its own at 20% volatility with one fixed direction. Every row uses data up to its own day only.
On the old years (DATA=data/old0) there is no funding, premium or open interest: 67 sleeves.
usage: sleeves.py END WORKERS   (END: first day not loaded, or "all") -> <DATA>/pool_<END>_X.npy [sleeve, day, coin] and pool_<END>.npz: names, fam, syms, net and gross daily returns alone"""
import sys, numpy as np, pandas as pd, old as O, engine as E, signals as S, newsig as N
FAM = ("strength", "calm", "funding", "turnover", "reversal", "trend", "market", "events")
def start(end="all"): O.D.init(end) if end != "all" else O.init(np.load(f"{E.D}/bybit_w0.npz")["W0"])
def scale(W, mw=1): L = O.D.L; W = np.nan_to_num(np.asarray(W, float)); return S.vol_target(L, W, O.V.net(L, W), .2, max_gross=10, max_w=mw)
def rank(x): L = O.D.L; x = np.asarray(x, float); return scale(S.xs(L, np.asarray(S.universe(L, 60)), pd.DataFrame(np.where(np.isfinite(x), x, np.nan)), .4, 5, "beta"))
def pct(x, n=365): return (2 * pd.Series(np.asarray(x, float)).rolling(n, min_periods=120).rank(pct=True) - 1).fillna(0).values      # -1 lowest .. 1 highest of its year
def tr(s, v, ks): return sum(np.tanh(s.diff(k) / (v * k ** .5) * 1.5).fillna(0) for k in ks) / len(ks)
def premium():     # mean premium of the perp over the index, each day
    P = O.D.P; T = len(P["dates"]); f = {s: i for i, s in enumerate(np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"])}; x = np.asarray(np.load(f"{E.D}/prem4.npy", mmap_mode="r")[:T * 6][:, [f[s] for s in P["syms"]]], float); return pd.DataFrame(np.nanmean(x.reshape(T, 6, -1), 1))
def openint():     # open interest at the end of each day, coins and dollars
    import glob; P = O.D.P; ix = {s: i for i, s in enumerate(P["syms"])}; di = pd.DatetimeIndex(P["dates"]); M = np.full((2,) + P["close"].shape, np.nan)
    for f in glob.glob(f"{E.D}/metrics/*.npz"): z = np.load(f); r = di.get_indexer(pd.to_datetime(z["date"])); c = np.array([ix.get(s, -1) for s in z["sym"]]); m = (r >= 0) & (c >= 0); M[:, r[m], c[m]] = z["v"][m][:, 2, :2].T
    M[~(M > 0)] = np.nan; return pd.DataFrame(M[0]), pd.DataFrame(M[1])
def index():       # equal-risk basket of the 30 most traded coins: weights, its log price and volatility
    L = O.D.L; U = np.asarray(S.universe(L, 30, 60)); w = np.nan_to_num(np.where(U, 1 / L["vol"].values, 0)) / np.maximum(U.sum(1), 5)[:, None]; r = pd.Series((np.vstack([np.zeros((1, w.shape[1])), w[:-1]]) * np.nan_to_num(L["ret"].values)).sum(1)); return w, r, r.cumsum(), r.ewm(halflife=20, min_periods=10).std()
def event(ev, side):    # equal risk in the coins with the event, at most a tenth of the side each, against the other liquid coins
    L = O.D.L; U = np.asarray(S.universe(L, 60)); iv = np.nan_to_num(1 / L["vol"].values); n = ev.sum(1, keepdims=True); s = np.where(ev, iv, 0); s = s / np.maximum(s.sum(1, keepdims=True), 1e-9) * np.minimum(.5, .1 * n); l = np.where(U & ~ev, iv, 0); l = l / np.maximum(l.sum(1, keepdims=True), 1e-9); be = np.nan_to_num(L["beta"].values, nan=1.); return side * (s - l * ((s * be).sum(1) / np.maximum((l * be).sum(1), 1e-9))[:, None])
def family(k):
    P, L = O.D.P, O.D.L; R = {}; lc, vol, ret = L["lc"], L["vol"], L["ret"]; on = lc.notna(); b, e = L["btc"], L["eth"]; T, C = lc.shape; new = lambda *a: N.scores(a)[0]
    if k == "strength":
        for q in (7, 14, 30, 60, 120): R[f"risen {q}d"] = S.f_mom(L, q)
        for q in (7, 14, 30, 60): R[f"risen {q}d without BTC"] = S.f_resmom(L, q)
        for q in (30, 60, 90): R[f"near {q}d high"] = S.f_hi(L, q)
        for q in (14, 30, 60): R[f"steady path {q}d"] = S.f_smooth(L, q)
        for q in (5, 10, 20): R[f"closes high {q}d"] = S.f_clv(L, q)
        x = new("gain", "peers", "us hours"); R["above price paid"], R["its peers rose"], R["rose in US hours"] = x["gain"], x["peers"], x["us hours"]; R["rose late in the day"] = pd.DataFrame(np.nansum(N.hourly()[:, 20:24], 1)).where(on).rolling(5, min_periods=1).mean()
    elif k == "calm":
        R["low volatility 20d"], R["low volatility 60d"] = S.f_lowvol(L, 20), S.f_lowvol(L, 60); R["no big up days"], R["not skewed up"], R["low beta"] = S.f_max(L, 20), S.f_skew(L, 30), S.f_beta(L); x = new("down beta", "correlation", "jumps", "steady turnover"); R["low down-beta"] = -x["down beta"]; R["low correlation"], R["jumps down"], R["steady turnover"] = x["correlation"], x["jumps"], x["steady turnover"]
    elif k == "funding" and not O.OLD:
        for q in (1, 3, 7, 14, 30): R[f"pays least {q}d"] = S.f_carry(L, q)
        for q in (1, 3, 7): R[f"funding fell {q}d"] = S.f_dcarry(L, q, 30)
        R["steady funding"] = -L["fs"].rolling(30, min_periods=15).std(); p = premium(); R["below index 1d"], R["below index 7d"] = -p, -p.rolling(7, min_periods=4).mean()
    elif k == "turnover":
        R["quieter than usual"], R["turnover apart from price"], R["illiquid"], R["large turnover"], R["old"] = S.f_volsurge(L), S.f_pvcorr(L), S.f_illiq(L), S.f_size(L), S.f_age(L); R["expensive per coin"] = new("unit price")["unit price"]
        if not O.OLD: q = pd.DataFrame(np.where(P["qv"] > 0, P["qv"], np.nan)); q7, q30 = q.rolling(7, min_periods=4).mean(), q.rolling(30, min_periods=10).mean(); o, v = openint(); lo = np.log(o); R["open interest grew less"] = -((lo - lo.shift(7)) - (np.log(q7) - np.log(q7.shift(7)))); R["little open interest"] = -(np.log(v.rolling(3, min_periods=1).mean()) - np.log(q30))
    elif k == "reversal":
        for q in (1, 2, 5): R[f"fell {q}d"] = S.f_rev(L, q)
        x = new("gap", "long reversal"); R["fell behind its peers"], R["fell in the last year"], R["good weekday"] = x["gap"], x["long reversal"], S.f_season(L)
    R = {n: rank(x) for n, x in R.items()}
    if k == "trend":
        U = np.asarray(S.universe(L, 30, 60))
        for q in (5, 10, 20, 40, 80, 160): R[f"trend {q}d"] = scale(S.trend(L, U, (q,)))
        for q in (20, 40, 80): R[f"breakout {q}d"] = scale(S.breakout(L, U, q, q // 2))
        res = S._resid(L); cs = res.fillna(0).cumsum().where(on); rv = res.ewm(halflife=20, min_periods=10).std().clip(lower=.005); w = np.nan_to_num((tr(cs, rv, (10, 20, 40)) / vol).where(U, 0).values) / np.maximum(U.sum(1), 5)[:, None]; w[:, b] = 0; w[:, b] = -(w * np.nan_to_num(L["beta"].values, nan=1.)).sum(1); R["trend apart from BTC"] = scale(w, 5)
    if k == "market":
        w, r, s, v = index(); M = np.zeros((T, C)); M[:, b], M[:, e] = .5 / vol.values[:, b], .5 / vol.values[:, e]; U = np.asarray(S.universe(L, 60)); mk = lambda g, B: scale(B * np.nan_to_num(np.asarray(g, float))[:, None], 5); UM = np.zeros((T, C), bool); UM[:, [b, e]] = np.asarray(S.universe(L, 100))[:, [b, e]]
        for n, ks in (("fast", (5, 10, 20)), ("slow", (40, 80, 160))): R[f"basket trend {n}"] = mk(tr(s, v, ks), w); R[f"BTC and ETH trend {n}"] = scale(S.trend(L, UM, ks), 5)
        R["alts against BTC"] = N.altbtc(); q = lc[e] - lc[b]; vq = q.diff().ewm(halflife=20, min_periods=10).std(); g = np.nan_to_num((tr(q, vq, (10, 20, 40, 80)) / vq).values); W = np.zeros((T, C)); W[:, e], W[:, b] = g, -g; R["ETH against BTC"] = scale(W, 5)
        ab = (lc > lc.rolling(50, min_periods=40).mean()).where(U & on); R["share of coins rising"] = mk(2 * ab.mean(axis=1) - 1, w)
        if not O.OLD: R["funding low for its year"] = mk(-pct(L["fs"].where(U).median(axis=1).rolling(7, min_periods=4).mean()), M)
        R["market fell 3d"] = mk(-np.tanh(s.diff(3) / (v * 3 ** .5)), M); R["market calmer than usual"] = mk(-pct(r.rolling(10).std() / r.rolling(60).std()), M); W8 = np.stack([r.shift(7 * i - 1).values for i in range(1, 27)]); R["good weekday for the market"] = mk(np.tanh(W8.mean(0) / np.maximum(W8.std(0), 1e-9) * 26 ** .5), M); q = np.log(pd.Series(np.where(U, np.nan_to_num(P["qv"]), 0).sum(1)).replace(0, np.nan)); R["market turnover rising"] = mk(pct(q.rolling(5).mean() - q.rolling(60, min_periods=40).mean()), M)
    if k == "events":
        ok = P["tradable"] & np.asarray(L["crypto"])[None] & (P["adv"] >= 1e7) & np.isfinite(P["close"]); U = np.asarray(S.universe(L, 60)); z = ret / vol.shift(1); held = lambda h: (h.rolling(5, min_periods=1).max() > 0).values & U
        R["new listings short"] = scale(event(ok & (P["age"] >= 7) & (P["age"] <= 60) & vol.notna().values, -1)); R["after a jump short"] = scale(event(held(((z > 3) & (ret > np.log(1.15))).astype(float)), -1)); R["after a crash long"] = scale(event(held(((z < -3) & (ret < np.log(.85))).astype(float)), 1))
    return R
def job(a):
    end, k = a; start(end); R = family(k); s = {n: [E.simulate(O.D.P, w, band=.2, cost_mult=m)["net"] for m in (1., 0.)] for n, w in R.items()}; keep = np.any([np.abs(w).max(0) > 0 for w in R.values()], 0) if R else np.zeros(len(O.D.P["syms"]), bool)
    return k, list(R), keep, [w[:, keep].astype(np.float32) for w in R.values()], [s[n][0] for n in R], [s[n][1] for n in R], np.array(O.D.P["syms"])
def load(end): z = np.load(f"{E.D}/pool_{end}.npz", allow_pickle=True); return z, np.load(f"{E.D}/pool_{end}_X.npy", mmap_mode="r")
if __name__ == "__main__":
    from concurrent.futures import ProcessPoolExecutor
    end, w = sys.argv[1], int(sys.argv[2])
    with ProcessPoolExecutor(w, max_tasks_per_child=1) as ex: Q = [q for q in ex.map(job, [(end, k) for k in FAM]) if q[1]]
    T = len(Q[0][4][0]); C = len(Q[0][6]); names = [n for q in Q for n in q[1]]; X = np.lib.format.open_memmap(f"{E.D}/pool_{end}_X.npy", "w+", np.float32, (len(names), T, C)); i = 0
    for q in Q:
        for x in q[3]: X[i][:, q[2]] = x; i += 1
    X.flush(); np.savez_compressed(f"{E.D}/pool_{end}.npz", names=np.array(names), fam=np.array([q[0] for q in Q for _ in q[1]]), syms=Q[0][6], net=np.array([x for q in Q for x in q[4]]).T, gross=np.array([x for q in Q for x in q[5]]).T)
    print(len(names), "sleeves,", T, "days,", C, "coins;", {q[0]: len(q[1]) for q in Q})
