"""Binance spot 1h candles before perps existed: every USDT and BTC pair, delisted ones included, 2017-07..2020-09 -> data/old_spot/<PAIR>.parquet.   usage: fetch_old.py SHARD NSHARDS"""
import os, re, sys, pandas as pd
from concurrent.futures import ThreadPoolExecutor
from fetch import listing, get, klines, D
OUT, LAST = f"{D}/old_spot", "2020-09"
def one(s, ex):
    f = f"{OUT}/{s}.parquet"
    if os.path.exists(f): return 0
    K = [k for k in listing(f"data/spot/monthly/klines/{s}/1h/") if k.endswith(".zip") and k[-11:-4] <= LAST]
    if not K: return 0
    d = pd.concat([klines(x) for x in ex.map(get, K)]).drop_duplicates("t").sort_values("t"); d.to_parquet(f + ".tmp"); os.replace(f + ".tmp", f); return len(K)
if __name__ == "__main__":
    i, n = int(sys.argv[1]), int(sys.argv[2]); os.makedirs(OUT, exist_ok=True); S = sorted(q.split("/")[-2] for q in listing("data/spot/monthly/klines/", "/")); S = [s for s in S if re.fullmatch(r"[A-Z0-9]+(USDT|BTC)", s)]; bad = got = 0
    with ThreadPoolExecutor(12) as ex:
        for s in S[i::n]:
            try: got += one(s, ex)
            except Exception as e: bad += 1; print("FAIL", s, repr(e)[:150], flush=True)
    print("shard", i, "of", len(S), "pairs:", got, "files, failures", bad, flush=True)
