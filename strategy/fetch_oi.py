"""Open interest and the share of accounts that are long, once an hour, for every coin-day in or near the top 100 (Bybit publishes both) -> data/oi/<SHARD>_<YEAR>.npz: day, coin, 24 samples of [open interest in coins, accounts long / accounts short, taker buy / sell]
usage: fetch_oi.py SHARD NSHARDS YEAR"""
import io, os, sys, time, zipfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np, pandas as pd, tails as TL
from fetch import S, B, D
UNI = os.environ.get("UNI", ""); WIDE = UNI != ""      # a wider universe (wide, all): only what is not there yet, in files of its own (w..., a...)
COL = ["sum_open_interest", "count_long_short_ratio", "sum_taker_long_short_vol_ratio"]
def wanted(year):
    G = TL.load(f"{year + 1}-01-01", *TL.UNIS[UNI]); d = pd.DatetimeIndex(G["t"][23::24]) - pd.Timedelta(days=1); U = G["U"][23::24]; V = U.copy()
    for k in range(1, 9): V[:-k] |= U[k:]      # the week before a coin comes in: its inputs look back that far
    V[1:] |= U[:-1]; T, C = np.nonzero(V & (d.year == year)[:, None]); return [(str(d[t].date()), G["syms"][c]) for t, c in zip(T, C)]
def one(x):
    d, s = x
    for n in range(4):
        try:
            r = S.get(f"{B}/data/futures/um/daily/metrics/{s}/{s}-metrics-{d}.zip", timeout=30)
            if r.status_code == 404: return None
            r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); f = pd.read_csv(io.BytesIO(z.read(z.namelist()[0])), usecols=["create_time"] + COL); m = ((pd.to_datetime(f["create_time"]) - pd.Timestamp(d)).dt.total_seconds().values / 60); o = np.full((24, 3), np.nan, np.float32); v = f[COL].values.astype(float); i = np.argsort(m); m, v = m[i], v[i]
            for h in range(24):      # the last sample stamped inside hour h, at most 30 minutes old when the hour closes
                j = np.searchsorted(m, (h + 1) * 60, "left") - 1
                if j >= 0 and m[j] >= h * 60 + 30: o[h] = v[j]
            return o
        except Exception: time.sleep(.5 + n)
    return "err"
if __name__ == "__main__":
    i, n, y = map(int, sys.argv[1:4]); O = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data/oi"); os.makedirs(O, exist_ok=True); L = wanted(y); t = time.time(); pre = UNI[:1]
    if WIDE: have = set(); [have.update(zip(z["day"].tolist(), z["sym"].tolist())) for f in os.listdir(O) if f.endswith(f"_{y}.npz") and not f.startswith(pre) for z in [np.load(f"{O}/{f}", allow_pickle=True)]]; L = [x for x in L if x not in have]
    L = L[i::n]
    with ThreadPoolExecutor(40) as ex: R = list(ex.map(one, L))
    ok = [j for j, r in enumerate(R) if isinstance(r, np.ndarray)]; np.savez_compressed(f"{O}/{pre}{i}_{y}.npz", day=np.array([L[j][0] for j in ok]), sym=np.array([L[j][1] for j in ok]), v=np.array([R[j] for j in ok])); print(y, i, len(L), "wanted", len(ok), "read", sum(isinstance(r, str) for r in R), "errors", round(time.time() - t), "s", flush=True)
