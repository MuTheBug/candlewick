# fourteenth search, idea 4c: still more readings (volume and price together, shape of the volatility, late reactions to the market, funding and open interest in their own range) and what the coins that move alike are doing.
# usage: UNI=all z9.py make   -> data/z9a_<END>_more2.npy | z9.py group SHARD NSHARDS | z9.py join NSHARDS   -> data/z9a_<END>_group.npy
import os, sys, time
import numpy as np, pandas as pd, numba as nb, tails as TL, engine2 as E2, relearn as RL, second as S2, second_fit as SF
from rounds.z7 import END, D, ew
ME = ("z9a" if SF.ALL else "z9") + SF.PH; T = S2.total
@nb.njit(cache=True)
def since(x, k):      # hours since the highest value of the last k hours (NaN: skipped)
    n, N = x.shape; o = np.full((n, N), np.nan, np.float32); q = np.zeros(n, np.int64)
    for j in range(N):
        a = 0; b = 0
        for t in range(n):
            if x[t, j] == x[t, j]:
                while b > a and x[q[b - 1], j] <= x[t, j]: b -= 1
                q[b] = t; b += 1
            while b > a and q[a] <= t - k: a += 1
            if b > a: o[t, j] = t - q[a]
    return o
def back(x, k): return np.vstack([np.full((k, x.shape[1]), np.nan), x[:-k]])
def cor(x, y, k, least=None):      # correlation of x and y over the last k rows
    g = np.isfinite(x) & np.isfinite(y); x, y = np.where(g, x, 0.), np.where(g, y, 0.); n = T(g.astype(float), k).astype(float); n = np.where(n >= (least or k // 3), n, np.nan); sx, sy = T(x, k) / n, T(y, k) / n; return ((T(x * y, k) / n - sx * sy) / np.sqrt(np.maximum((T(x * x, k) / n - sx ** 2) * (T(y * y, k) / n - sy ** 2), 1e-18))).astype(np.float32)
def span(x, k, least=None): p = pd.DataFrame(x).rolling(k, min_periods=least or k // 3); lo, hi = p.min().values, p.max().values; return ((x - lo) / np.where(hi > lo, hi - lo, np.nan)).astype(np.float32)
def more2(G, ti, ci, crowd=None):
    from rounds.w4 import crowd_data
    U, r, v, m, lc, qv, h, l, c = (G[x] for x in ("U", "r", "vol", "m", "lc", "qv", "h", "l", "c")); n, N = r.shape; F = {}; q4 = (ti + 1) // 4 - 1; Q = n // 4
    put = lambda k, x: F.__setitem__(k, np.asarray(x, np.float32)[ti, ci] if np.ndim(x) == 2 else np.asarray(x, np.float32)[ti]); put4 = lambda k, x: F.__setitem__(k, np.asarray(x, np.float32)[q4, ci] if np.ndim(x) == 2 else np.asarray(x, np.float32)[q4])
    live = np.isfinite(r); z = np.where(live, r, 0.).astype(float); med = lambda x: np.nanmedian(np.where(U, x, np.nan), 1); own = lambda x: x - med(x)[:, None]; mm = m[:, None].astype(float)
    put("place in range 4320h", span(c, 4320, 720)); put("hours since the half-year high", since(h, 4320)); put("hours since the month's high", since(h, 720)); put("hours since the month's low", since(-l, 720)); y = T(z, 8760); past = np.vstack([np.full((8759, N), False), live[: n - 8759]]) if n > 8760 else np.zeros((n, N), bool); put("move 8760h", np.where(past, y / (v * 8760 ** .5), np.nan)); del y, past
    w = {k: np.log(T(qv, k) / k + 1) for k in (1, 4, 24, 168, 720)}
    for a, b in ((1, 168), (4, 168), (24, 720)): put(f"own turnover {a}h/{b}h", own(w[a] - w[b]))
    lq = np.where(live, np.log(qv + 1), np.nan); dq = lq - back(lq, 1); ar = np.where(live, np.abs(z) / v, np.nan); zr_ = np.where(live, z / v, np.nan)
    for k in (168, 720): put(f"turnover with size of moves {k}h", cor(ar, lq, k)); put(f"turnover change with moves {k}h", cor(np.clip(zr_, -6, 6), dq, k)); put(f"turnover with price {k}h", cor(lc, lq, k))
    del dq, ar
    for k in (24, 168): put(f"busiest hour of {k}h", pd.DataFrame(qv).rolling(k, min_periods=k // 2).max().values / (T(qv, k) + 1)); put(f"move where it was traded {k}h", T(z * qv, k) / (T(qv, k) + 1) * k ** .5 / v)
    put("illiquidity 168h", np.log((T(np.abs(z), 168) + 1e-6) / (T(qv, 168) + 1)))
    up, dn = z * z * (z > 0), z * z * (z < 0); rg = np.where(live & (h > l), np.log(np.where(h > l, h, 1.) / np.where(h > l, l, 1.)), 0.)
    for k in (24, 168, 720): put(f"rises against falls {k}h", .5 * np.log((T(up, k) + 1e-9) / (T(dn, k) + 1e-9))); put(f"ranges against moves {k}h", .5 * np.log((T(rg ** 2, k) / 2.7726 + 1e-9) / (T(up, k) + T(dn, k) + 1e-9)))
    put("volatility 4h/usual", .5 * np.log((T(up, 4) + T(dn, 4) + 1e-9) / 4 / v ** 2)); lr = np.where(rg > 0, np.log(np.maximum(rg, 1e-5)), np.nan)
    for k in (168, 720): put(f"jumpiness of ranges {k}h", pd.DataFrame(lr).rolling(k, min_periods=k // 3).std().values)
    put("range 24h", np.log(pd.DataFrame(h).rolling(24, min_periods=12).max().values / pd.DataFrame(l).rolling(24, min_periods=12).min().values) / (v * 24 ** .5)); put("biggest hour of 720h", pd.DataFrame(np.abs(z)).rolling(720, min_periods=240).max().values / v); del lr, rg, up, dn
    z1 = back(z, 1)
    for k in (168, 720): put(f"goes on 1h {k}h", T(z * np.nan_to_num(z1), k) / (T(z * z, k) + 1e-12))
    m1 = np.nan_to_num(back(mm, 1)); m4 = T(mm, 4); m4 = np.nan_to_num(back(np.nan_to_num(m4), 1)); res = z - np.nan_to_num(ew(z * mm, 720, 240) / ew(mm ** 2, 720, 240)) * mm
    for k, q in (("last hour", m1), ("last 4 hours", m4)): b = ew(res * q, 720, 240) / ew(np.repeat(q ** 2, 1, 1), 720, 240); put(f"late reaction, {k}", b); put(f"late reaction to come, {k}", b * (mm if k == "last hour" else np.nan_to_num(T(mm, 4))) / v)
    f = {k: T(G["fund"], k) / k * 24 for k in (24, 168, 720, 2160)}
    for k in (24, 168): put(f"own funding {k}h", own(f[k])); put(f"all funding {k}h", med(f[k]))
    put("funding 24h in its range", span(f[24], 2160, 336)); put("funding 720h less 2160h", f[720] - f[2160]); pr = RL.premium(G)[:Q]; U4 = U[3::4][:Q]; me = np.nanmedian(np.where(U4, pr, np.nan), 1); put4("own premium 4h", pr - me[:, None]); p24 = pd.DataFrame(pr).rolling(6, min_periods=3).mean().values; mp = np.nanmedian(np.where(U4, p24, np.nan), 1); put4("own premium 24h", p24 - mp[:, None]); put4("all premium 24h", mp); put4("premium 24h in its range", span(p24, 180, 40))
    oi, ls = crowd_data(G) if crowd is None else crowd; late = lambda x: np.vstack([np.full((1, N), np.nan, np.float32), x[:-1]]); ff = lambda x: pd.DataFrame(x).ffill(limit=3).values; oi, ls = np.log(ff(late(np.where(oi > 0, oi, np.nan)))), np.log(ff(late(np.where(ls > 0, ls, np.nan))))
    for k in (720, 2160): put(f"open interest in its range {k}h", span(oi, k, 168))
    put("own open interest 336h", own(oi - back(oi, 336))); o4, l4 = oi[3::4][:Q], lc[3::4][:Q]; do, dl = o4 - back(o4, 1), l4 - back(l4, 1); do = np.clip(do, -.5, .5); dl = np.clip(dl, -.5, .5)
    for k in (42, 180): put4(f"open interest with price {k // 6}d", cor(do, dl, k))
    put("accounts long in their range 720h", span(ls, 720, 168)); put("accounts long 720h", ls - back(ls, 720)); d = ls - back(ls, 24); put("own accounts long 24h", own(d)); s4, ds = ls[3::4][:Q], None; ds = np.clip(s4 - back(s4, 1), -.5, .5); put4("accounts long with price 30d", cor(ds, dl, 180)); val = oi + lc; tot = np.log(np.nansum(np.where(U, np.exp(val), 0.), 1) + 1); sh = val - tot[:, None]; put("share of all open interest against usual", sh - pd.DataFrame(sh).rolling(720, min_periods=168).mean().values); del val, sh, oi, ls
    bt = z[:, G["btc"]][:, None]; vb = v[:, G["btc"]]; mt = lambda x, k: T(x, k)[:, 0]; put("bitcoin 720h", mt(bt, 720) / (vb * 720 ** .5)); put("coins less bitcoin 720h", mt(mm - bt, 720) / (vb * 720 ** .5)); put("bitcoin's volatility 24h/usual", .5 * np.log(mt(bt ** 2, 24) / 24 / vb ** 2 + 1e-9))
    for k in (24, 168): put(f"share rising {k}h", np.nanmean(np.where(U, T(z, k) > 0, np.nan), 1))
    return F
SEEN = ["own 4h", "own 24h", "own 72h", "own 168h", "own 720h", "turnover 4h/168h", "turnover 24h/720h", "funding 24h", "funding 168h", "premium 4h", "volatility 24h/usual", "open interest 24h", "open interest 168h", "accounts long", "accounts long 24h", "same hours 20d", "money flow 24h", "price against paid 168h"]      # what is asked of the coins that move alike
LESS = ["turnover 24h/720h", "funding 24h", "premium 4h", "open interest 24h", "accounts long", "volatility 24h/usual"]      # and where the coin stands apart from them
def alike(G, rows, A, ti, ci, warm=S2.WARM):      # A: [row, SEEN] on the rows (ti, ci). Means over the coins that move with the coin beyond what moves all, weighted by how much
    U, v = G["U"], G["vol"]; ever = np.where(U.any(0))[0]; v = v[:, ever]; at = np.full(U.shape[1], -1); at[ever] = np.arange(len(ever)); lc = np.log(G["c"][3::4][:, ever]); r4 = np.diff(lc, axis=0, prepend=np.nan); vl = np.vstack([np.full((1, len(ever)), np.nan), v[3::4][:-1]]) * 2; live = np.isfinite(r4) & np.isfinite(vl); z4 = np.where(live, np.clip(r4 / vl, -5, 5), 0.); N = len(ever); S, W = np.zeros((N, N)), np.zeros((N, N)); a = .5 ** (1 / S2.HL); q = max(0, (rows[0] + 1) // 4 - S2.OLD - warm); lo, hi = np.searchsorted(ti, rows, "left"), np.searchsorted(ti, rows, "right"); o = []
    for t, i, j in zip(rows, lo, hi):
        while q <= (t + 1) // 4 - 1 - S2.OLD: S2.add(S, W, z4[q], live[q], a); q += 1
        B = A[i:j]
        if j - i < 5: o.append(np.full(B.shape, np.nan, np.float32)); continue
        P = S2.inverse(S2.shape(S, W, at[ci[i:j]], S2.SHRINK)); s = np.sqrt(np.diag(P)); w = np.maximum(-P / np.outer(s, s), 0.); np.fill_diagonal(w, 0.); g = np.isfinite(B); o.append((w @ np.where(g, B, 0.) / np.maximum(w @ g.astype(float), 1e-6)).astype(np.float32))
    return np.vstack(o), lo[0], hi[-1]
if __name__ == "__main__":
    t0 = time.time(); what = sys.argv[1]; z = np.load(f"{D}/{SF.NAME}_{END}_rows.npz", allow_pickle=True); ti, ci = z["ti"], z["ci"]
    if what == "make": G = TL.base(E2.load(END)); F = more2(G, ti, ci); X = np.stack([np.where(np.isfinite(x), np.clip(x, -1e6, 1e6), np.nan).astype(np.float32) for x in F.values()], 1); np.save(f"{D}/{ME}_{END}_more2.npy", X); open(f"{D}/{ME}_{END}_more2.names", "w").write("\n".join(F)); q = pd.DataFrame(X[::20], columns=list(F)); print(X.shape, round(time.time() - t0), "s"); print(q.describe(percentiles=[.05, .5, .95]).T[["mean", "std", "5%", "50%", "95%"]].assign(missing=q.isna().mean()).round(3).to_string())
    else:
        X = np.load(f"{D}/{SF.NAME}_{END}_X.npy", mmap_mode="r"); M = np.load(f"{D}/{'z7a' if SF.ALL else 'z7'}_{END}_more.npy", mmap_mode="r"); nm = list(z["names"]); mn = open(f"{D}/{'z7a' if SF.ALL else 'z7'}_{END}_more.names").read().split("\n"); A = np.stack([np.asarray(X[:, nm.index(s)] if s in nm else M[:, mn.index(s)]) for s in SEEN], 1)
        if what == "group": i, n = int(sys.argv[2]), int(sys.argv[3]); G = TL.base(E2.load(END)); rows = np.unique(ti); b = np.linspace(0, len(rows), n + 1).astype(int); o, lo, hi = alike(G, rows[b[i]:b[i + 1]], A, ti, ci); np.savez(f"{D}/{ME}_{END}_g{i}.npz", o=o, lo=lo, hi=hi); print("group", i, o.shape, round(time.time() - t0), "s", flush=True)
        if what == "join": n = int(sys.argv[2]); O = np.full((len(ti), len(SEEN)), np.nan, np.float32); [O.__setitem__(slice(int(q["lo"]), int(q["hi"])), q["o"]) for q in (np.load(f"{D}/{ME}_{END}_g{i}.npz") for i in range(n))]; X_ = np.hstack([O] + [A[:, [SEEN.index(s)]] - O[:, [SEEN.index(s)]] for s in LESS]); np.save(f"{D}/{ME}_{END}_group.npy", X_); open(f"{D}/{ME}_{END}_group.names", "w").write("\n".join([f"alike: {s}" for s in SEEN] + [f"apart: {s}" for s in LESS])); [os.remove(f"{D}/{ME}_{END}_g{i}.npz") for i in range(n)]; print("group table", X_.shape, "missing", np.isnan(X_).mean(0).round(2).max(), round(time.time() - t0), "s")
