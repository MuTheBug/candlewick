"""Hourly panels (hours x symbols, float32) from data/raw -> data/h_{c,h,l,qv,fund}.npy. Same symbols and clock as panel.npz."""
import os
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
from panel import D, H, T0, T1, ND
NH = ND * 24
def one(a):
    i, s = a; k = pd.read_parquet(f"{D}/raw/{s}.parquet"); k = k[(k.t >= T0) & (k.t < T1) & (k.qv > 0)]; ix = ((k.t.values - T0) // H).astype(int)
    for f in ("c", "h", "l", "qv"): np.load(f"{D}/h_{f}.npy", mmap_mode="r+")[ix, i] = k[f].values
    p = f"{D}/fund/{s}.parquet"
    if os.path.exists(p):   # rate stamped at hour x is paid by whoever holds at x; row x-1 is the hour that ends there
        f = pd.read_parquet(p); t = f.t.values // 60000 * 60000; m = (t > T0) & (t < T1); np.add.at(np.load(f"{D}/h_fund.npy", mmap_mode="r+")[:, i], ((t[m] - T0) // H - 1).astype(int), f.rate.values[m])
if __name__ == "__main__":
    syms = np.load(f"{D}/panel.npz", allow_pickle=True)["syms"]
    for f, v in (("c", np.nan), ("h", np.nan), ("l", np.nan), ("qv", 0), ("fund", 0)):
        a = np.lib.format.open_memmap(f"{D}/h_{f}.npy", "w+", np.float32, (NH, len(syms))); a[:] = v; a.flush()
    with ProcessPoolExecutor(4) as ex: list(ex.map(one, enumerate(syms), chunksize=8))
