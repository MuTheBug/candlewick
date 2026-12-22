"""Binance spot daily turnover for every perp that has a spot market -> data/spot_qv.npz (dates x perp symbols, USDT).   usage: fetch_spot.py"""
import re, numpy as np, pandas as pd
from concurrent.futures import ThreadPoolExecutor
from fetch import listing, get, klines, D
z = np.load(f"{D}/panel.npz", allow_pickle=True); syms, dates = list(z["syms"]), pd.DatetimeIndex(z["dates"]); have = set(q.split("/")[-2] for q in listing("data/spot/monthly/klines/", "/"))
base = lambda s: re.sub(r"^(1000000|1000|1M)(?=[A-Z])", "", s); M = {s: base(s) if base(s) in have else s for s in syms}; M = {s: b for s, b in M.items() if b in have}
def keys(b): return [k for k in listing(f"data/spot/monthly/klines/{b}/1d/") if k.endswith(".zip") and k[-11:-4] >= "2020-01"]
def one(k):
    try: d = klines(get(k)); t = d["t"].values.astype("int64"); t = np.where(t > 10 ** 14, t // 1000, t); return k.split("/")[4], pd.to_datetime(t, unit="ms").normalize(), d["qv"].values.astype(float), d["tbqv"].values.astype(float)
    except Exception as e: return k, None, repr(e)[:80], None
if __name__ == "__main__":
    with ThreadPoolExecutor(16) as ex: K = [k for q in ex.map(keys, sorted(set(M.values()))) for k in q]; print(len(M), "perps with spot,", len(K), "files", flush=True); R = list(ex.map(one, K))
    bad = [r for r in R if r[1] is None]; print("failed", len(bad), bad[:3]); Q, B = (pd.DataFrame(np.nan, index=dates, columns=sorted(set(M.values()))) for _ in range(2)); ix = {c: i for i, c in enumerate(Q.columns)}
    q, b = Q.values.copy(), B.values.copy()
    for s, d, v, tb in (r for r in R if r[1] is not None): p = dates.get_indexer(d); m = p >= 0; q[p[m], ix[s]] = v[m]; b[p[m], ix[s]] = tb[m]
    out = np.full((2, len(dates), len(syms)), np.nan)
    for j, s in enumerate(syms):
        if s in M: out[0, :, j] = q[:, ix[M[s]]]; out[1, :, j] = b[:, ix[M[s]]]
    np.savez_compressed(f"{D}/spot_qv.npz", syms=np.array(syms), qv=out[0].astype(np.float32), tb=out[1].astype(np.float32)); print(np.isfinite(out[0]).sum(1)[::365])
