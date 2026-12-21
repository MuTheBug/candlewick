"""data/prem/* -> data/prem4.npy (4h bars x symbols, float32): mean of open, high, low, close of the premium index in each bar"""
import numpy as np, pandas as pd, os
from concurrent.futures import ThreadPoolExecutor
from panel import D, H, T0, ND
sy = np.load(f"{D}/panel.npz", allow_pickle=True)["syms"]; A = np.full((ND * 6, len(sy)), np.nan, np.float32)
def one(a):
    i, s = a; p = f"{D}/prem/{s}.parquet"
    if os.path.exists(p): d = pd.read_parquet(p); j = (d.t.values - T0) // (4 * H); m = (j >= 0) & (j < len(A)) & ((d.t.values - T0) % (4 * H) == 0); A[j[m].astype(int), i] = d[["o", "h", "l", "c"]].values.astype(float).mean(1)[m]
with ThreadPoolExecutor(4) as ex: list(ex.map(one, enumerate(sy)))
np.save(f"{D}/prem4.npy", A); print("bars filled", np.isfinite(A).mean().round(3), "coins", np.isfinite(A).any(0).sum())
