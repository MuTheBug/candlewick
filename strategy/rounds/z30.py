# fifteenth search: readings nobody has used yet: who is in a hurry (turnover bought by takers), how many trades and how large they are, how often funding is paid, how much is traded on the spot market.
# usage: z30.py grids   -> data/new/h_tb.npy, h_n.npy [hour, coin] from data/new/raw | UNI=all [DATA END PHASE] z30.py make   -> data/z30a[h]_<END>_more3.npy
import os, sys, time
import numpy as np, pandas as pd, tails as TL, engine2 as E2, second as S2, second_fit as SF
END = os.environ.get("END", "2024-01-01"); D = SF.D; ME = ("z30a" if SF.ALL else "z30") + SF.PH; T = S2.total; NEW = f"{D}/new"
def grids():
    from concurrent.futures import ProcessPoolExecutor
    syms = list(np.load(f"{NEW}/panel.npz", allow_pickle=True)["syms"]); shape = np.load(f"{NEW}/h_qv.npy", mmap_mode="r").shape; o = [np.full(shape, np.nan, np.float32) for _ in range(2)]
    for i, s in enumerate(syms):
        d = pd.read_parquet(f"{NEW}/raw/{s}.parquet", columns=["t", "tbqv", "n"]); h = ((d.t.values - E2.T0.value // 10 ** 6) // 3600000).astype(int); k = (h >= 0) & (h < shape[0]); o[0][h[k], i] = d.tbqv.values[k]; o[1][h[k], i] = d.n.values[k]
    np.save(f"{NEW}/h_tb.npy", o[0]); np.save(f"{NEW}/h_n.npy", o[1]); print("coins", len(syms), "hours", shape[0], "filled", np.isfinite(o[0]).mean().round(3))
def grid(name, G): s = {x: i for i, x in enumerate(np.load(f"{NEW}/panel.npz", allow_pickle=True)["syms"])}; return np.asarray(np.load(f"{NEW}/{name}.npy", mmap_mode="r")[: G["n"]][:, [s[x] for x in G["syms"]]], float)
def ew(x, h, n): return pd.DataFrame(x).ewm(halflife=h, min_periods=n).mean().values
def span(x, k, least): p = pd.DataFrame(x).rolling(k, min_periods=least); lo, hi = p.min().values, p.max().values; return (x - lo) / np.where(hi > lo, hi - lo, np.nan)
def cor(x, y, k):      # correlation over the last k rows
    g = np.isfinite(x) & np.isfinite(y); x, y = np.where(g, x, 0.), np.where(g, y, 0.); n = T(g.astype(float), k).astype(float); n = np.where(n >= k // 3, n, np.nan); a, b = T(x, k) / n, T(y, k) / n; return (T(x * y, k) / n - a * b) / np.sqrt(np.maximum((T(x * x, k) / n - a ** 2) * (T(y * y, k) / n - b ** 2), 1e-18))
def more3(G, ti, ci, tb, nt, spot=True):
    U, r, v, q, lc = G["U"], G["r"], G["vol"], np.asarray(G["qv"], float), G["lc"]; n, N = r.shape; F = {}; live = np.isfinite(r); put = lambda k, x: F.__setitem__(k, np.asarray(x, np.float32)[ti, ci] if np.ndim(x) == 2 else np.asarray(x, np.float32)[ti]); q = np.where(np.isfinite(tb), np.nan_to_num(q), 0.); im = im0 = 2 * np.nan_to_num(tb) - q; nt = np.nan_to_num(nt); med = lambda x: np.nanmedian(np.where(U, x, np.nan), 1); own = lambda x: x - med(x)[:, None]
    f = {k: T(im, k) / (T(q, k) + 1) for k in (1, 4, 12, 24, 72, 168, 720)}
    for k in f: put(f"taker flow {k}h", f[k])
    for k in (4, 24): p = pd.DataFrame(np.where(live, f[k], np.nan)).rolling(720, min_periods=240); put(f"taker flow {k}h against usual", (f[k] - p.mean().values) / (p.std().values + 1e-6)); del p
    for k in (4, 24, 168): put(f"own taker flow {k}h", own(f[k]))
    put("all taker flow 4h", med(f[4])); put("all taker flow 24h", med(f[24])); put("bitcoin's taker flow 24h", f[24][:, G["btc"]]); h1 = np.where(live & (q > 0), im / np.maximum(q, 1.), np.nan); im = im - np.nan_to_num(f[720]) * q; del f      # from here on: beyond what is usual for the coin (takers sell a little more than they buy)
    x = np.clip(np.where(live, im / np.maximum(T(q, 168) / 168, 1.), 0.), -20, 20); y = np.clip(np.where(live, r / v, 0.), -8, 8); b = {h: ew(x * y, h, 168) / (ew(x * x, h, 168) + 1e-9) for h in (72, 720)}; put("price a unit of flow", b[720]); put("price a unit of flow, 3 days/usual", np.log(np.maximum(b[72], 1e-3) / np.maximum(b[720], 1e-3))); e = np.nan_to_num(y - b[720] * x)
    for k in (4, 24, 72, 168): put(f"move beyond its flow {k}h", T(e, k) / k ** .5)
    del e, b
    for k in (168, 720): put(f"flow with price {k}h", cor(h1, np.where(live, y, np.nan), k))
    put("flow goes on 168h", cor(h1, np.vstack([np.full((1, N), np.nan), h1[:-1]]), 168)); one = np.abs(np.nan_to_num(h1))
    for k in (24, 168): put(f"one-sided flow {k}h", T(one, k) / k)
    del one; s = {k: np.log((T(q, k) + 1) / (T(nt, k) + 1)) for k in (1, 4, 24, 168, 720)}; m = {k: np.log((T(nt, k) + 1) / k) for k in (4, 24, 168, 720)}
    for a, c in ((1, 24), (4, 168), (24, 720)): put(f"trade size {a}h/{c}h", s[a] - s[c])
    put("own trade size 168h", own(s[168])); put("own trade size 4h/168h", own(s[4] - s[168]))
    for a, c in ((4, 168), (24, 720)): put(f"trades {a}h/{c}h", m[a] - m[c])
    del s, m; put("large trades buy 168h", cor(np.where(live & (nt > 0), np.log((q + 1) / np.maximum(nt, 1)), np.nan), h1, 168)); cv = np.cumsum(im, 0); sp = {k: span(np.where(live, cv, np.nan), k, k // 3) for k in (168, 720, 2160)}
    for k in sp: put(f"flow in its range {k}h", sp[k])
    for k in (168, 720): put(f"flow less price in the range {k}h", sp[k] - span(lc, k, k // 3))
    del cv, sp; fu = (np.nan_to_num(G["fund"]) != 0).astype(float); put("funding payments 24h", T(fu, 24)); put("funding payments 24h less 720h", T(fu, 24) - T(fu, 720) / 30)
    if spot:      # daily, of the days that are over
        z = np.load(f"{D}/spot_qv.npz", allow_pickle=True); at = {a: i for i, a in enumerate(z["syms"])}; j = [at[a] for a in G["syms"]]; days = n // 24; g = lambda k: (lambda a: np.vstack([a, np.full((max(0, days - len(a)), N), np.nan)]))(np.asarray(z[k][:days][:, j], float)); sq, sb = g("qv"), g("tb"); pq = q[: days * 24].reshape(days, 24, N).sum(1); d = (ti + 1) // 24 - 1; roll = lambda a, k: pd.DataFrame(a).rolling(k, min_periods=max(1, k // 2)).sum().values; putd = lambda k, a: F.__setitem__(k, np.asarray(a, np.float32)[d, ci])
        R = {k: np.log((roll(sq, k) + 1) / (roll(np.where(np.isfinite(sq), pq, np.nan), k) + 1)) for k in (1, 7, 30)}; putd("spot against futures 7d", R[7]); putd("spot against futures 1d/30d", R[1] - R[30]); putd("spot taker flow 1d", 2 * sb / (sq + 1) - 1); putd("spot taker flow 7d", 2 * roll(sb, 7) / (roll(sq, 7) + 1) - 1); putd("spot flow less futures flow 7d", 2 * roll(sb, 7) / (roll(sq, 7) + 1) - 1 - roll(im0[: days * 24].reshape(days, 24, N).sum(1), 7) / (roll(pq, 7) + 1))
    return F
if __name__ == "__main__":
    t0 = time.time()
    if sys.argv[1] == "grids": grids()
    if sys.argv[1] == "make": z = np.load(f"{D}/{SF.NAME}_{END}_rows.npz", allow_pickle=True); G = TL.base(E2.load(END)); F = more3(G, z["ti"], z["ci"], grid("h_tb", G), grid("h_n", G)); X = np.stack([np.where(np.isfinite(x), np.clip(x, -1e6, 1e6), np.nan).astype(np.float32) for x in F.values()], 1); np.save(f"{D}/{ME}_{END}_more3.npy", X); open(f"{D}/{ME}_{END}_more3.names", "w").write("\n".join(F)); q = pd.DataFrame(X[::20], columns=list(F)); print(X.shape, round(time.time() - t0), "s"); print(q.describe(percentiles=[.05, .5, .95]).T[["mean", "std", "5%", "50%", "95%"]].assign(missing=q.isna().mean()).round(3).to_string())
    print(round(time.time() - t0), "s")
