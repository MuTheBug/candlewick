# eleventh search, step 3: new inputs for the rows of w2's table. usage: w4.py minutes|peers END   -> data/w4_<END>_<which>.npy and .names
import sys, time, numpy as np, pandas as pd, tails as TL, engine2 as E2
from rounds.w2 import D
def total(x, k): c = np.vstack([np.zeros((1, x.shape[1])), np.cumsum(np.nan_to_num(x), 0, dtype=np.float64)]); o = np.full(x.shape, np.nan); o[k - 1:] = c[k:] - c[:-k]; return o
def minutes(G, hi, ci):      # from minute candles: the last 5 to 30 minutes, the kind of movement within the hours, which side the turnover was on
    M = E2.minutes(G, ["c30", "c45", "c50", "c55", "c60", "q50", "q55", "q60", "rv", "bv", "ac", "r3", "sv", "vwap", "up", "down", "quiet"]); g = {k: np.asarray(v, np.float32) for k, v in M.items()}; v, F = G["vol"], {}; put = lambda k, x: F.__setitem__(k, np.asarray(x, np.float32)[hi, ci]); U = G["U"]; q = G["qv"]
    own = lambda x: x - np.nanmean(np.where(U, x, np.nan), 1)[:, None]
    for m, f in ((5, "c55"), (10, "c50"), (15, "c45"), (30, "c30")): x = np.log(g["c60"] / g[f]) / (v * (m / 60) ** .5); put(f"move {m}m", x); put(f"own {m}m", own(x))
    put("turnover last 15m", np.log((g["q50"] + g["q55"] + g["q60"]) * 4 / np.maximum(q, 1) + .05)); r2 = np.nan_to_num(G["r"]) ** 2
    for k in (1, 24, 168): put(f"minutes against hours {k}h", np.log((total(g["rv"], k) + 1e-9) / (total(r2, k) + (1e-7 if k > 1 else 1e-6)))); put(f"jumps {k}h", 1 - 1.57 * total(g["bv"], k) / (total(g["rv"], k) + 1e-9))
    for k in (4, 24, 168): put(f"bounce {k}h", total(g["ac"], k) / (total(g["rv"], k) + 1e-9)); put(f"skew {k}h", total(g["r3"], k) / (total(g["rv"], k) + 1e-9) ** 1.5 * k ** .5)
    for k in (1, 4, 12, 24, 72, 168, 720): put(f"side {k}h", total(g["sv"], k) / (total(q, k) + 1))
    w = np.nan_to_num(g["vwap"]) * q
    for k in (1, 4, 24, 168): put(f"price against paid {k}h", np.log(G["c"] / (total(w, k) / (total(q * np.isfinite(g["vwap"]), k) + 1e-9))) / (v * k ** .5))
    for k in (1, 24): put(f"biggest minute up {k}h", TL.roll(g["up"], k, "max")); put(f"biggest minute down {k}h", TL.roll(g["down"], k, "min"))
    put("quiet minutes 24h", total(g["quiet"], 24)); put("price per turnover 24h", np.log(total(np.abs(np.nan_to_num(G["r"])), 24) / (total(q, 24) + 1) * 1e9 + 1e-6)); return F
def inverse(C, low=.08): L, V = np.linalg.eigh(C); K = (V * np.maximum(L, low)) @ V.T; d = np.sqrt(np.diag(K)); return np.linalg.inv(K / np.outer(d, d))      # pairwise correlations need not fit together: mend, then invert
def peers(G, hi, ci, hl=180, s=.4):      # what is left of a coin's movement once all the others are known: z regressed on the rest, through the inverse of the shrunk correlations of the day
    U, v, r = G["U"], G["vol"], np.nan_to_num(G["r"]); n, N = r.shape; lc = np.log(G["c"][3::4]); r4 = np.diff(lc, axis=0, prepend=np.nan); live = np.isfinite(r4); vl = np.vstack([np.full((1, N), np.nan), v[3::4][:-1]]) * 2; z4 = np.where(live & np.isfinite(vl), np.clip(r4 / vl, -5, 5), 0.); C = E2.corr(z4, live & np.isfinite(vl), float(hl), 6, s); F = {}; hs = (1, 4, 12, 24, 72, 168, 720); Z = {k: total(r, k) / (np.concatenate([np.repeat(v[:1], k, 0), v[:-k]]) * k ** .5) for k in hs}; out = {k: np.full((n, N), np.nan, np.float32) for k in hs}; rest = np.full((n, N), np.nan, np.float32); lead = {k: np.full((n, N), np.nan, np.float32) for k in (1, 4, 24)}
    for d in range(1, n // 24 + (n % 24 > 0)):
        a, b = d * 24, min(n, d * 24 + 24); act = np.where(U[a:b].any(0))[0]
        if len(act) < 5 or d * 24 // 24 >= len(C): continue
        P = inverse(C[d][np.ix_(act, act)].astype(float)); dg = np.diag(P)
        for k in hs: x = np.clip(np.nan_to_num(Z[k][a:b][:, act]), -8, 8); e = x @ P / np.sqrt(dg); out[k][a:b, act] = e; (lead[k].__setitem__((slice(a, b), act), x - e / np.sqrt(dg)) if k in lead else None)
        rest[a:b, act] = 1 / np.sqrt(dg)
    f = lambda x: x[hi, ci]
    for k in hs: F[f"beyond peers {k}h"] = f(out[k])
    for k in lead: F[f"peers say {k}h"] = f(lead[k])
    F["share beyond peers"] = f(rest); return F
def crowd_data(G):      # open interest (coins) and accounts long / accounts short as published near the end of each hour
    import glob
    ix = {x: i for i, x in enumerate(G["syms"])}; n, N = G["c"].shape; oi, ls = (np.full((n, N), np.nan, np.float32) for _ in range(2))
    for f in sorted(glob.glob(f"{D}/oi/*.npz")):
        z = np.load(f, allow_pickle=True); z = {q: z[q] for q in ("day", "sym", "v")}; d = ((pd.to_datetime(z["day"]) - TL.T0) // pd.Timedelta(days=1)).values
        for k, (a, s) in enumerate(zip(d * 24, z["sym"])):
            j = ix.get(s, -1)
            if j >= 0 and a + 24 <= n: oi[a:a + 24, j], ls[a:a + 24, j] = z["v"][k, :, 0], z["v"][k, :, 1]
    return oi, ls
def crowd(G, hi, ci, data=None):      # open interest and the share of accounts that are long, both as published an hour before at the latest
    n, N = G["c"].shape; oi, ls = crowd_data(G) if data is None else data
    late = lambda x: np.vstack([np.full((1, N), np.nan, np.float32), x[:-1]]); oi, ls = late(np.where(oi > 0, oi, np.nan)), late(np.where(ls > 0, ls, np.nan)); ff = lambda x: pd.DataFrame(x).ffill(limit=3).values; oi, ls = np.log(ff(oi)), np.log(ff(ls)); U, v = G["U"], G["vol"]; F = {}; lc = np.log(G["c"]); f = lambda x: np.asarray(x, np.float32)[hi, ci]
    back = lambda x, k: np.vstack([np.full((k, N), np.nan), x[:-k]]); own = lambda x: x - np.nanmedian(np.where(U, x, np.nan), 1)[:, None]
    for k in (1, 4, 12, 24, 72, 168, 720): x = oi - back(oi, k); F[f"open interest {k}h"] = f(x); (F.__setitem__(f"own open interest {k}h", f(own(x))) if k in (4, 24, 168) else None)
    for k in (4, 24, 168): F[f"open interest with the move {k}h"] = f((oi - back(oi, k)) * np.sign(lc - back(lc, k)))
    val = oi + lc; tv = pd.DataFrame(G["qv"]).rolling(168, min_periods=24).mean().values * 24; F["open interest in days of turnover"] = f(val - np.log(tv + 1)); m = pd.DataFrame(val).ewm(halflife=360, min_periods=100).mean().values; F["open interest against usual"] = f(val - m)
    F["accounts long"] = f(ls); F["own accounts long"] = f(own(ls)); mu = pd.DataFrame(ls).ewm(halflife=240, min_periods=48).mean().values; F["accounts long against usual"] = f(ls - mu)
    for k in (1, 4, 24, 72, 168): F[f"accounts long {k}h"] = f(ls - back(ls, k))
    F["all accounts long"] = f(np.repeat(np.nanmedian(np.where(U, ls, np.nan), 1)[:, None], N, 1)); F["all open interest 24h"] = f(np.repeat(np.nanmedian(np.where(U, oi - back(oi, 24), np.nan), 1)[:, None], N, 1)); return F
if __name__ == "__main__":
    t = time.time(); which, end = sys.argv[1], sys.argv[2]; G = TL.base(E2.load(end)); z = np.load(f"{D}/w2_{end}{E2.TAG}.npz", allow_pickle=True); F = {"minutes": minutes, "peers": peers, "crowd": crowd}[which](G, z["ti"], z["ci"]); X = np.stack([np.clip(np.where(np.isfinite(x), x, np.nan), -1e6, 1e6).astype(np.float32) for x in F.values()], 1); np.save(f"{D}/w4_{end}_{which}{E2.TAG}.npy", X); open(f"{D}/w4_{end}_{which}{E2.TAG}.names", "w").write("\n".join(F)); q = pd.DataFrame(X[::50], columns=list(F)); print(X.shape, round(time.time() - t), "s"); print(q.describe(percentiles=[.05, .5, .95]).T[["mean", "std", "5%", "50%", "95%"]].assign(missing=q.isna().mean()).round(3).to_string())
