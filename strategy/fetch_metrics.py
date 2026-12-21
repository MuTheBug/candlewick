"""Open interest and long/short account ratios, only for coins and days the strategy could pick (top 60 the day before..after).
-> data/metrics/<SHARD>_<FROM>.npz with samples every 8h.   usage: fetch_metrics.py SHARD NSHARDS FROM TO"""
import io, os, sys, zipfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np, pandas as pd
import ml
from fetch import S, B, D
i, n, a, b = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3], sys.argv[4]; os.makedirs(f"{D}/metrics", exist_ok=True)
G = ml.load(b, 24); U = ml.universe(G, 60, 25); V = U.copy(); V[:-1] |= U[1:]; V[1:] |= U[:-1]; V[7:] |= U[:-7]; V[:-7] |= U[7:]
day = G["t"] - pd.Timedelta(days=1); T, C = np.nonzero(V & (day >= a)[:, None]); T, C = T[i::n], C[i::n]; COL = ["sum_open_interest", "sum_open_interest_value", "count_toptrader_long_short_ratio", "sum_toptrader_long_short_ratio", "count_long_short_ratio", "sum_taker_long_short_vol_ratio"]
def one(x):
    t, c = x; s = G["syms"][c]; d = str(day[t].date())
    for _ in range(3):
        try:
            r = S.get(f"{B}/data/futures/um/daily/metrics/{s}/{s}-metrics-{d}.zip", timeout=30)
            if r.status_code == 404: return None
            r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); f = pd.read_csv(io.BytesIO(z.read(z.namelist()[0]))); h = pd.to_datetime(f["create_time"]); o = []
            for e in (8, 16, 24):   # last sample at or before the hour, at most 2h old
                m = (h <= day[t] + pd.Timedelta(hours=e)) & (h > day[t] + pd.Timedelta(hours=e - 2)); o.append(f.loc[m, COL].iloc[-1].values.astype(float) if m.any() else np.full(6, np.nan))
            return np.array(o)
        except Exception: err = True
    return "err"
with ThreadPoolExecutor(24) as ex: R = list(ex.map(one, zip(T, C)))
ok = [j for j, r in enumerate(R) if isinstance(r, np.ndarray)]; print(i, len(R), "wanted", len(ok), "got", sum(isinstance(r, str) for r in R), "errors", flush=True)
np.savez_compressed(f"{D}/metrics/{i}_{a}.npz", date=np.array([str(day[T[j]].date()) for j in ok]), sym=np.array([G["syms"][C[j]] for j in ok]), v=np.array([R[j] for j in ok]))
