"""Minute candles of single coin-days, from the same archive -> data/min/<SYM>_<DAY>.parquet"""
import io, os, zipfile, numpy as np, pandas as pd, fetch as F
from concurrent.futures import ThreadPoolExecutor
M = F.D + "/min"
def get(a):
    s, d = a; f = f"{M}/{s}_{d}.parquet"
    if not os.path.exists(f):
        r = F.S.get(f"{F.B}/data/futures/um/daily/klines/{s}/1m/{s}-1m-{d}.zip", timeout=60)
        if r.status_code == 404: return None
        r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); x = F.klines(z.read(z.namelist()[0])).astype({"t": np.int64}); x.to_parquet(f + ".tmp"); os.replace(f + ".tmp", f)
    return pd.read_parquet(f)
def many(L, n=24):
    os.makedirs(M, exist_ok=True)
    with ThreadPoolExecutor(n) as ex: return dict(zip(L, ex.map(get, L)))
