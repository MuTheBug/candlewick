"""Minute candles of every coin-month in or near the top 100 -> data/m5/<SYM>_<YYYY-MM>.npy, one row of numbers per hour (FIELDS). The minutes themselves are not kept.
usage: fetch_minutes.py SHARD NSHARDS FROM TO      (months, TO not included; shards run side by side and can be resumed)"""
import io, os, sys, zipfile, time
from concurrent.futures import ThreadPoolExecutor
import numpy as np, pandas as pd, tails as TL
from fetch import S, B, D
FIELDS = [f"{k}{m}" for k in "chlq" for m in range(5, 61, 5)] + ["m1", "m2", "m3", "rv", "bv", "ac", "r3", "sv", "tb", "vwap", "up", "down", "quiet"]      # 5-minute closes, highs, lows, turnover; the price 1, 2, 3 minutes into the hour; then sums over its minutes
def wanted(a, b):      # coin-months: in the universe on a day of the month, the one before it or the first days after it
    G = TL.load(str(pd.Timestamp(b).date()), *((200, 14, 3e6) if os.environ.get("UNI") == "wide" else ())); d = pd.DatetimeIndex(G["t"][23::24]) - pd.Timedelta(days=1); U = pd.DataFrame(G["U"][23::24], index=d, columns=G["syms"]); M = U.groupby(d.strftime("%Y-%m")).any(); W = M | M.shift(1, fill_value=False) | M.shift(-1, fill_value=False); W = W[(W.index >= a) & (W.index < b)]; return [(s, m) for m in W.index for s in W.columns[W.loc[m]]]
def rows(x, month):      # x: minute candles -> one row per hour of the month
    t0 = pd.Timestamp(month + "-01").value // 10 ** 6; H = pd.Period(month).days_in_month * 24; T = H * 60; i = ((x.t.values - t0) // 60000).astype(int); k = (i >= 0) & (i < T); i = i[k]; g = lambda f, z: (lambda v: (v.__setitem__(i, x[f].values[k]), v)[1])(np.full(T, z, np.float64)); c, h, l, q, tb = g("c", np.nan), g("h", np.nan), g("l", np.nan), g("qv", 0.), g("tbqv", 0.)
    if not np.isfinite(c).any(): return None
    q0 = q <= 0; c[q0] = h[q0] = l[q0] = np.nan; f = pd.Series(c).ffill(limit=360).values; r = np.diff(np.log(f), prepend=np.nan); r = np.where(np.isfinite(r), r, 0.); R = r.reshape(H, 60); Q = q.reshape(H, 60); sg = np.sqrt(np.maximum(pd.Series(r ** 2).rolling(1440, min_periods=120).mean().shift(1).values, 1e-10)).reshape(H, 60); sg = np.where(np.isfinite(sg), sg, np.nanmedian(sg) if np.isfinite(sg).any() else 1e-3); five = lambda v, how: getattr(np, how)(v.reshape(H, 12, 5), 2)
    p = np.roll(r, 1); p[0] = 0; F = f.reshape(H, 60); tot = Q.sum(1); vw = np.nansum(np.nan_to_num(((np.nan_to_num(h) + np.nan_to_num(l) + np.nan_to_num(c)) / 3).reshape(H, 60)) * Q, 1) / np.where(tot > 0, tot, np.nan)
    with np.errstate(all="ignore"): o = np.hstack([F[:, 4::5], five(np.where(np.isfinite(h), h, -np.inf), "max"), five(np.where(np.isfinite(l), l, np.inf), "min"), five(q, "sum"), F[:, :3], (R ** 2).sum(1)[:, None], (np.abs(r) * np.abs(p)).reshape(H, 60).sum(1)[:, None], (r * p).reshape(H, 60).sum(1)[:, None], (R ** 3).sum(1)[:, None], (np.clip(R / sg, -2, 2) / 2 * Q).sum(1)[:, None], tb.reshape(H, 60).sum(1)[:, None], vw[:, None], (R / sg).max(1)[:, None], (R / sg).min(1)[:, None], (Q <= 0).sum(1)[:, None].astype(float)])
    o[~np.isfinite(o)] = np.nan; return o.astype(np.float32)
def one(a):
    s, m = a; f = f"{D}/m5/{s}_{m}.npy"
    if os.path.exists(f): return 0
    for n in range(4):
        try:
            r = S.get(f"{B}/data/futures/um/monthly/klines/{s}/1m/{s}-1m-{m}.zip", timeout=90)
            if r.status_code == 404: return 404
            r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); raw = z.read(z.namelist()[0]); x = pd.read_csv(io.BytesIO(raw), header=0 if raw[:4] == b"open" else None, names=["t", "o", "h", "l", "c", "v", "ct", "qv", "n", "tbv", "tbqv", "x"], usecols=["t", "h", "l", "c", "qv", "tbqv"]); o = rows(x, m)
            if o is None: return 404
            np.save(f + ".tmp.npy", o); os.replace(f + ".tmp.npy", f); return 1
        except Exception as e: err = repr(e); time.sleep(1 + n)
    return f"{s} {m} {err[:120]}"
if __name__ == "__main__":
    i, n, a, b = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3], sys.argv[4]; os.makedirs(f"{D}/m5", exist_ok=True); L = wanted(a, b); L = L[i::n]; t = time.time()
    with ThreadPoolExecutor(5) as ex: R = list(ex.map(one, L))
    print(i, len(L), "wanted", sum(r == 1 for r in R), "read", sum(r == 0 for r in R), "there already", sum(r == 404 for r in R), "not in the archive", [r for r in R if isinstance(r, str)][:3], round(time.time() - t), "s", flush=True)
