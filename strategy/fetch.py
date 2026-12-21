"""Download Binance USD-M perp 1h klines + funding (all symbols ever listed, incl. delisted).

usage: fetch.py SHARD NSHARDS   -> data/raw/<SYMBOL>.parquet, data/fund/<SYMBOL>.parquet
Shards are independent and resumable, so run them side by side.
"""
import io, os, re, sys, zipfile, hashlib
from concurrent.futures import ThreadPoolExecutor
import pandas as pd, requests
from requests.adapters import HTTPAdapter
from urllib3.util.retry import Retry

B = "https://s3-ap-northeast-1.amazonaws.com/data.binance.vision"
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")
S = requests.Session()
S.mount("https://", HTTPAdapter(pool_maxsize=16, max_retries=Retry(5, backoff_factor=0.5, status_forcelist=[500, 502, 503, 504])))
COLS = ["t", "o", "h", "l", "c", "v", "ct", "qv", "n", "tbv", "tbqv", "x"]

def listing(prefix, delim=""):
    out, marker = [], ""
    while True:
        x = S.get(B, params={"prefix": prefix, "delimiter": delim, "marker": marker}, timeout=60).text
        got = re.findall(r"<CommonPrefixes><Prefix>([^<]*)" if delim else r"<Key>([^<]*)", x)
        out += got
        if "<IsTruncated>true" not in x or not got:
            return out
        marker = got[-1]

def get(key):
    r = S.get(f"{B}/{key}", timeout=60); r.raise_for_status()
    want = S.get(f"{B}/{key}.CHECKSUM", timeout=60).text.split()[0]
    if hashlib.sha256(r.content).hexdigest() != want:
        raise IOError("checksum " + key)
    z = zipfile.ZipFile(io.BytesIO(r.content))
    return z.read(z.namelist()[0])

def klines(raw):
    return pd.read_csv(io.BytesIO(raw), header=0 if raw[:4] == b"open" else None, names=COLS)[["t", "o", "h", "l", "c", "qv", "tbqv", "n"]]

def funding(raw):
    d = pd.read_csv(io.BytesIO(raw)); d.columns = ["t", "hrs", "rate"]; return d

def run(sym, kind, ex):
    sub, tail, parse = (("raw", f"klines/{sym}/1h/", klines), ("fund", f"fundingRate/{sym}/", funding))[kind]
    f = f"{D}/{sub}/{sym}.parquet"
    if os.path.exists(f): return
    keys = [k for k in listing(f"data/futures/um/monthly/{tail}") if k.endswith(".zip")]
    if not keys: return
    df = pd.concat([parse(x) for x in ex.map(get, keys)]).drop_duplicates("t").sort_values("t")
    df.to_parquet(f + ".tmp"); os.replace(f + ".tmp", f)

if __name__ == "__main__":
    i, n = int(sys.argv[1]), int(sys.argv[2])
    for s in ("raw", "fund"): os.makedirs(f"{D}/{s}", exist_ok=True)
    syms = [p.split("/")[-2] for p in listing("data/futures/um/monthly/klines/", "/")]
    syms = sorted(s for s in syms if re.fullmatch(r"[A-Z0-9]+USDT", s))
    if i == 0: print(len(syms), "symbols", flush=True)
    bad = 0
    with ThreadPoolExecutor(12) as ex:
        for s in syms[i::n]:
            for k in (0, 1):
                try: run(s, k, ex)
                except Exception as e: bad += 1; print("FAIL", s, k, repr(e)[:200], flush=True)
    print("shard", i, "done, failures", bad, flush=True)
