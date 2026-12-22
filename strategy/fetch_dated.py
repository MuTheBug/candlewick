"""Dated futures (USDT and coin margined quarterlies) daily closes, and spot turnover against the Turkish lira -> data/dated.npz, data/try_qv.npz.   usage: fetch_dated.py"""
import re, numpy as np, pandas as pd
from concurrent.futures import ThreadPoolExecutor
from fetch import listing, get, klines, D
def ts(d): t = d["t"].values.astype("int64"); return pd.to_datetime(np.where(t > 10 ** 14, t // 1000, t), unit="ms").normalize()
def job(a):
    k, name = a
    try: d = klines(get(k)); return name, ts(d), d["c"].values.astype(float), d["qv"].values.astype(float)
    except Exception as e: return k, None, repr(e)[:80], None
def pull(pre, names, ex):
    K = [(k, s) for s, q in zip(names, ex.map(lambda s: listing(f"{pre}{s}/1d/"), names)) for k in q if k.endswith(".zip")]; R = list(ex.map(job, K)); bad = [r for r in R if r[1] is None]; print(pre, len(names), "names", len(K), "files, failed", len(bad), bad[:2], flush=True); return [r for r in R if r[1] is not None]
if __name__ == "__main__":
    dates = pd.date_range("2020-01-01", "2026-11-30")
    with ThreadPoolExecutor(24) as ex:
        o = []
        for m in ("um", "cm"): pre = f"data/futures/{m}/monthly/klines/"; o += pull(pre, [s for s in (q.split("/")[-2] for q in listing(pre, "/")) if re.search(r"_\d{6}$", s)], ex)
        nm = sorted({r[0] for r in o}); C = np.full((len(dates), len(nm)), np.nan); ix = {s: i for i, s in enumerate(nm)}
        for s, d, c, _ in o: p = dates.get_indexer(d); C[p[p >= 0], ix[s]] = c[p >= 0]
        np.savez_compressed(f"{D}/dated.npz", names=np.array(nm), close=C)
        pre = "data/spot/monthly/klines/"; t = [s for s in (q.split("/")[-2] for q in listing(pre, "/")) if s.endswith("TRY")]; o = pull(pre, t, ex); C = np.full((len(dates), len(t)), np.nan); Q = C.copy(); ix = {s: i for i, s in enumerate(t)}
        for s, d, c, q in o: p = dates.get_indexer(d); C[p[p >= 0], ix[s]] = c[p >= 0]; Q[p[p >= 0], ix[s]] = q[p >= 0]
        np.savez_compressed(f"{D}/try_qv.npz", names=np.array(t), close=C, qv=Q)
