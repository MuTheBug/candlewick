"""The daily panels with the day starting at 08:00 or 16:00 UTC -> data/panel_o{8,16}.npz (with rv4).   usage: panel_off.py 8|16"""
import glob, os, sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd
import panel as A, panel4h as B
off = int(sys.argv[1]); A.T0 += off * A.H; A.ND -= 1; A.T1 = A.T0 + A.ND * A.DAY; B.T0, B.T1, B.ND = A.T0, A.T1, A.ND
if __name__ == "__main__":
    syms = list(np.load(f"{A.D}/panel.npz", allow_pickle=True)["syms"])
    with ProcessPoolExecutor(2) as ex: R = [r for r in ex.map(A.one, syms, chunksize=8) if r]; rv = np.stack(list(ex.map(B.one, [r[0] for r in R], chunksize=8)), 1)
    np.savez(f"{A.D}/panel_o{off}.npz", syms=np.array([r[0] for r in R]), dates=pd.date_range("2020-01-01", periods=A.ND).values, rv4=rv, **{k: np.stack([r[1][k] for r in R], 1) for k in R[0][1] if k != "path"}); print(off, rv.shape)
