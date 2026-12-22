"""Order book depth (Binance USD-M, one snapshot every ~30 s: money resting within 1-5% of the price), for the 40 coins most traded that day, 2023-01 on.
-> data/depth/<SHARD>.npz: date, sym, v[n, 24 hours, 10 levels] = mean USDT resting within -5 -4 -3 -2 -1 +1 +2 +3 +4 +5 % (float32, NaN = hour missing).   usage: fetch_depth.py SHARD NSHARDS"""
import io, os, sys, zipfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np, pandas as pd, pyarrow as pa, pyarrow.csv as pc
import dev3 as X, signals as S
from fetch import S as Q, B, D
i, n = int(sys.argv[1]), int(sys.argv[2]); os.makedirs(f"{D}/depth", exist_ok=True); X.init(None); U = np.asarray(S.universe(X.L, 40)); V = U.copy()
for k in (1, 2): V[:-k] |= U[k:]                      # the two days before a coin comes in as well, for the averages
day = pd.DatetimeIndex(X.P["dates"]); T, C = np.nonzero(V & np.asarray(day >= "2023-01-01")[:, None]); T, C = T[i::n], C[i::n]; LV = np.array([-5, -4, -3, -2, -1, 1, 2, 3, 4, 5]); opt = pc.ConvertOptions(column_types={"percentage": pa.float64(), "notional": pa.float64(), "timestamp": pa.string()}, include_columns=["timestamp", "percentage", "notional"])
def one(x):
    s, d = X.P["syms"][x[1]], str(day[x[0]].date())
    for _ in range(3):
        try:
            r = Q.get(f"{B}/data/futures/um/daily/bookDepth/{s}/{s}-bookDepth-{d}.zip", timeout=40)
            if r.status_code == 404: return None
            r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); t = pc.read_csv(io.BytesIO(z.read(z.namelist()[0])), convert_options=opt)
            h = np.array([int(q[11:13]) for q in t["timestamp"].to_pylist()]); p = t["percentage"].to_numpy(); v = t["notional"].to_numpy(); j = np.searchsorted(LV, p); ok = (j < 10) & (LV[np.minimum(j, 9)] == p); ix = h[ok] * 10 + j[ok]
            c = np.bincount(ix, minlength=240); return np.where(c > 0, np.bincount(ix, v[ok], minlength=240) / np.maximum(c, 1), np.nan).reshape(24, 10).astype(np.float32)
        except Exception: pass
    return "err"
if __name__ == "__main__":
    with ThreadPoolExecutor(20) as ex: R = list(ex.map(one, zip(T, C)))
    ok = [k for k, r in enumerate(R) if isinstance(r, np.ndarray)]; np.savez(f"{D}/depth/{i}.npz", date=np.array([str(day[T[k]].date()) for k in ok]), sym=np.array([X.P["syms"][C[k]] for k in ok]), v=np.array([R[k] for k in ok])); print(i, len(R), "wanted", len(ok), "got", sum(isinstance(r, str) for r in R), "errors", flush=True)
