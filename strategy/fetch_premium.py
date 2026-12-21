"""4h premium-index candles (perp price against spot index) for every symbol in the panel -> data/prem/<SYMBOL>.parquet
usage: fetch_premium.py SHARD NSHARDS"""
import io, os, sys
from concurrent.futures import ThreadPoolExecutor
import numpy as np, pandas as pd
from fetch import D, listing, get
os.makedirs(f"{D}/prem", exist_ok=True)
def one(s):
    p = f"{D}/prem/{s}.parquet"
    if os.path.exists(p): return 0
    ks = [k for k in listing(f"data/futures/um/monthly/premiumIndexKlines/{s}/4h/") if k.endswith(".zip")]; out = []
    for k in ks:
        r = get(k); d = pd.read_csv(io.BytesIO(r), header=0 if r[:4] == b"open" else None).iloc[:, :5]; d.columns = ["t", "o", "h", "l", "c"]; out.append(d)
    if out: pd.concat(out).drop_duplicates("t").sort_values("t").to_parquet(p)
    return len(ks)
i, n = int(sys.argv[1]), int(sys.argv[2]); syms = np.load(f"{D}/panel.npz", allow_pickle=True)["syms"][i::n]
with ThreadPoolExecutor(16) as ex: print(i, sum(ex.map(one, syms)), "files")
