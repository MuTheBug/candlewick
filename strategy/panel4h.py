"""Adds rv4: daily realised volatility from 4-hour closes (what the phone app computes) -> data/rv4.npz"""
import os
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
from panel import D, ND, T0, T1, H
def one(sym):
    k = pd.read_parquet(f"{D}/raw/{sym}.parquet", columns=["t", "c", "qv"]); k = k[(k.t >= T0) & (k.t < T1) & (k.qv > 0)]
    c = np.full(ND * 24, np.nan); c[((k.t.values - T0) // H).astype(int)] = k.c.values.astype(float)
    c4 = pd.DataFrame(c.reshape(ND * 6, 4)).ffill(axis=1).values[:, -1]                      # last trade in each 4h bar
    r = np.log(pd.Series(c4)).diff().values.reshape(ND, 6)                                   # NaN next to a missing bar
    return np.sqrt(np.nansum(r ** 2, 1))
if __name__ == "__main__":
    s = np.load(f"{D}/panel.npz", allow_pickle=True)["syms"]
    with ProcessPoolExecutor(4) as ex: R = np.stack(list(ex.map(one, s, chunksize=16)), 1)
    np.savez(f"{D}/rv4.npz", rv4=R); print(R.shape)
