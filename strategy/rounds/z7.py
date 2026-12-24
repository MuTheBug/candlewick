# fourteenth search, idea 4b: more readings for the second engine's trees and networks. usage: UNI=wide z7.py make   -> data/z7_<END>_more.npy | z7.py trees NAME y|e H GROUPS(base,ranks,more) [key=value]   -> data/z7_<END>_<NAME>_<l><H>.npy and its rank correlations
import os, sys, time
import numpy as np, pandas as pd, tails as TL, engine2 as E2, relearn as RL, second as S2, second_fit as SF
END = os.environ.get("END", "2024-01-01"); D = SF.D; ME = ("z7a" if SF.ALL else "z7") + SF.PH
def ew(x, h, n): return pd.DataFrame(x).ewm(halflife=h, min_periods=n).mean().values
def more(G, ti, ci):      # every number known at the close of the row's hour
    U, r, v, m, lc, qv = G["U"], G["r"], G["vol"], G["m"], G["lc"], G["qv"]; n, N = r.shape; F = {}; put = lambda k, x: F.__setitem__(k, np.asarray(x, np.float32)[ti, ci] if np.ndim(x) == 2 else np.asarray(x, np.float32)[ti]); q = (ti + 1) // 4 - 1; put4 = lambda k, x: F.__setitem__(k, np.asarray(x, np.float32)[q, ci] if np.ndim(x) == 2 else np.asarray(x, np.float32)[q])
    x = np.nan_to_num(r - m[:, None]); Q = n // 4; b = x[: Q * 4].reshape(Q, 4, N).sum(1); live = np.isfinite(r[: Q * 4]).reshape(Q, 4, N).all(1); s = np.where(live, np.clip(b / np.maximum(v[3::4][:Q] * 2, 1e-6), -5, 5), np.nan)      # own 4-hour moves in usual sizes
    def same(lag, k, ahead=1):      # mean of the blocks at the same time of day (lag 6) or week (42), k times back, for the `ahead` blocks that follow the decision
        o = np.zeros((Q, N)); c = np.zeros((Q, N))
        for a in range(1, ahead + 1):
            for j in range(1, k + 1):
                d = lag * j - a
                if d >= 0: y = np.full((Q, N), np.nan); y[d:] = s[: Q - d]; g = np.isfinite(y); o += np.where(g, y, 0.); c += g
        return np.where(c >= max(2, k * ahead // 3), o / np.maximum(c, 1), np.nan) * (k * ahead) ** .5
    for k in (5, 10, 20, 40): put4(f"same hours {k}d", same(6, k))
    for k in (10, 40): put4(f"same half day {k}d", same(6, k, 3))
    for k in (4, 8): put4(f"same hours of the week {k}w", same(42, k)); put4(f"same day of the week {k}w", same(42, k, 6))
    pr = RL.premium(G)[:Q]; rm = lambda y, k: pd.DataFrame(y).rolling(k, min_periods=max(1, k // 2)).mean().values; p = {k: rm(pr, k // 4) for k in (4, 24, 72, 168, 720)}; sd = pd.DataFrame(pr).rolling(180, min_periods=40).std().values
    for k in (72, 168, 720): put4(f"premium {k}h", p[k])
    put4("premium 4h less 24h", p[4] - p[24]); put4("premium 24h less 168h", p[24] - p[168]); put4("premium 168h less 720h", p[168] - p[720]); put4("premium against usual", (p[4] - p[720]) / (sd + 1e-6)); put4("premium jumpiness", np.log(sd + 1e-6)); pb = pr[:, G["btc"]]; put4("premium of bitcoin", rm(pb[:, None], 6)[:, 0])
    R = pd.DataFrame(s)
    for k in (42, 180): put4(f"best 4h of {k // 6}d", R.rolling(k, min_periods=k // 2).max().values); put4(f"worst 4h of {k // 6}d", R.rolling(k, min_periods=k // 2).min().values); put4(f"skew {k // 6}d", R.rolling(k, min_periods=k // 2).skew().values)
    put4("kurtosis 30d", R.rolling(180, min_periods=90).kurt().values); d1 = s * np.vstack([np.full((1, N), np.nan), s[:-1]])
    for k in (42, 180, 540): put4(f"goes on 4h {k // 6}d", pd.DataFrame(d1).rolling(k, min_periods=k // 2).mean().values / (R ** 2).rolling(k, min_periods=k // 2).mean().values)
    s24 = pd.DataFrame(np.nan_to_num(s)).rolling(6).sum().values; put4("goes on 24h 90d", pd.DataFrame(np.nan_to_num(s) * np.vstack([np.full((1, N), np.nan), s24[:-1]])).rolling(540, min_periods=180).mean().values)
    h, l, c = G["h"], G["l"], G["c"]; cl = np.nan_to_num((2 * c - h - l) / np.maximum(h - l, 1e-12)); cl[~(h > l)] = 0.; up = np.sign(np.nan_to_num(r)); T = lambda y, k: S2.total(y, k)
    for k in (4, 24, 168, 720): t_ = T(qv, k) + 1; put(f"money flow {k}h", T(cl * qv, k) / t_); put(f"turnover on rises {k}h", T(up * qv, k) / t_)
    ty = np.nan_to_num((h + l + c) / 3) * qv
    for k in (24, 168, 720, 2160): put(f"price against paid {k}h", np.log(c / ((T(ty, k) + 1e-9) / (T(np.where(np.isfinite(c), qv, 0.), k) + 1e-9))) / (v * k ** .5))
    il = {k: np.log((T(np.abs(np.nan_to_num(r)), k) + 1e-6) / (T(qv, k) + 1)) for k in (24, 168, 720)}; put("illiquid 24h/720h", il[24] - il[720]); lq = np.log(qv + 1); put("turnover jumpiness 168h", pd.DataFrame(lq).rolling(168, min_periods=72).std().values)
    for k in (2160, 4320): y = T(np.nan_to_num(r), k); y[: k] = np.nan; past = np.vstack([np.full((k - 1, N), False), np.isfinite(r[: n - k + 1])]); put(f"move {k}h", np.where(past, y / (v * k ** .5), np.nan))
    hi = np.fmax.accumulate(np.where(np.isfinite(h), h, np.nan), 0); hi = np.fmax(hi, G["top"]) if "top" in G else hi; put("below its highest ever", np.log(c / hi)); lo = pd.DataFrame(l).rolling(4320, min_periods=720).min().values; put("above its half-year low", np.log(c / lo))
    be = {}; mm = m[:, None]
    for nm, w in (("up", mm > 0), ("down", mm < 0)): be[nm] = ew(np.nan_to_num(r) * mm * w, 720, 240) / ew(np.repeat(mm ** 2 * w, N, 1), 720, 240)
    put("beta when falling less rising", be["down"] - be["up"]); z = np.where(np.isfinite(r), r, 0.)
    for k in (72, 720): put(f"goes with the market {k}h", T(z * mm, k) / np.sqrt(T(z * z, k) * T(np.repeat(mm ** 2, N, 1), k) + 1e-12))
    bt = z[:, G["btc"]]; et = z[:, G["eth"] if "eth" in G else list(G["syms"]).index("ETHUSDT")]; cb = lambda y, k: T(y[:, None], k)[:, 0]; vb = v[:, G["btc"]]
    for k in (4, 24, 168): put(f"bitcoin {k}h", cb(bt, k) / (vb * k ** .5)); put(f"coins less bitcoin {k}h", cb(m - bt, k) / (vb * k ** .5)); put(f"ether less bitcoin {k}h", cb(et - bt, k) / (vb * k ** .5))
    for k in (24, 168): y = np.where(U, T(z, k) / (v * k ** .5), np.nan); put(f"spread of the coins {k}h", np.nanstd(y, 1))
    tq = np.nansum(np.where(U, qv, 0.), 1); put("all turnover 24h/720h", np.log((cb(tq, 24) / 24 + 1) / (cb(tq, 720) / 720 + 1))); put("number of coins", np.log(np.maximum(U.sum(1), 1))); return F
def ranks(ti, X): own = [j for j in range(X.shape[1]) if j not in SF.MARKET]; return np.hstack([SF.place(ti, np.asarray(X[:, own[k:k + 10]])) for k in range(0, len(own), 10)]).astype(np.float32)
def say(tag, Z, p, l="y"):
    from rounds.z6 import ic
    k = np.isfinite(p); big = Z["cost"] < 5.5e-4 + 3e-4 * 10 ** .5; f = lambda y, w=None: ic(Z["ti"][k], p[k], y[k], None if w is None else w[k]); L = {h: SF.label(Z, "y", h) for h in (12, 24, 48)}; yr = (Z["ti"] // 24) ; print(f"{tag:26s} rank corr 12, 24, 48 h: 100 most traded " + " ".join(f"{f(L[h], big):.4f}" for h in L) + " | all " + " ".join(f"{f(L[h]):.4f}" for h in L), flush=True)
if __name__ == "__main__":
    t0 = time.time()
    if sys.argv[1] == "make":
        z = np.load(f"{D}/{SF.NAME}_{END}_rows.npz", allow_pickle=True); G = TL.base(E2.load(END)); F = more(G, z["ti"], z["ci"]); X = np.stack([np.where(np.isfinite(x), np.clip(x, -1e6, 1e6), np.nan).astype(np.float32) for x in F.values()], 1); np.save(f"{D}/{ME}_{END}_more.npy", X); open(f"{D}/{ME}_{END}_more.names", "w").write("\n".join(F)); q = pd.DataFrame(X[::20], columns=list(F)); print(X.shape, round(time.time() - t0), "s"); print(q.describe(percentiles=[.05, .5, .95]).T[["mean", "std", "5%", "50%", "95%"]].assign(missing=q.isna().mean()).round(3).to_string())
    else:
        nm, l, h, gr = sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5].split(","); kv = {a.split("=")[0]: (float(a.split("=")[1]) if "." in a else int(a.split("=")[1])) for a in sys.argv[6:]}; rounds = kv.pop("rounds", 200); hl = kv.pop("fade", 0); SF.TREES.update(kv); Z, X = SF.table(END); P = [np.asarray(X)] if "base" in gr else []; P += [ranks(Z["ti"], X)] if "ranks" in gr else []; P += [np.load(f"{D}/{ME}_{END}_more.npy")] if "more" in gr else []; X_ = np.hstack(P) if len(P) > 1 else P[0]; del P
        import lightgbm as lgb
        ti, y = Z["ti"], SF.label(Z, l, h); out = np.full(len(ti), np.nan, np.float32)
        for a, b in SF.quarters("2021-07-01", "2024-01-01"): s, e = SF.row(a), SF.row(b) if b is not None else 10 ** 9; tr = np.where((ti < s - h - 2) & np.isfinite(y))[0]; te = np.where((ti >= s) & (ti < e))[0]; w = .5 ** ((s - ti[tr]) / 24 / 30.4 / hl) if hl else None; m = lgb.train(SF.TREES, lgb.Dataset(X_[tr], y[tr], weight=w, free_raw_data=True), rounds); out[te] = m.predict(X_[te], num_threads=1)
        p = SF.daily(out, h); p = p * np.asarray(X[:, SF.SHARE]) if l == "e" else p; np.save(f"{D}/{ME}_{END}_{nm}_{l}{h}.npy", p.astype(np.float32)); say(f"{nm} {l}{h} ({X_.shape[1]} inputs)", Z, p)
        if "more" in gr and l == "y": names = (list(Z["names"]) if "base" in gr else []) + ([f"rank {i}" for i in range(X_.shape[1])][: X_.shape[1] - (len(Z["names"]) if "base" in gr else 0) - len(open(f"{D}/{ME}_{END}_more.names").read().split("\n"))]) + open(f"{D}/{ME}_{END}_more.names").read().split("\n"); g = pd.Series(m.feature_importance("gain"), names); print("   looks at:", ", ".join(f"{i} {v:.1%}" for i, v in (g / g.sum()).sort_values(ascending=False).head(25).items()))
        print("  ", round(time.time() - t0), "s", flush=True)
