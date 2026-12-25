"""Hourly premium index (perp against its spot index: open, high, low, close of 720 samples an hour) of every coin -> data/prem1h/<SHARD>.npz: k [bar], i [coin of data/new/panel.npz], v [open, high, low, close] (float32).
usage: python3 -I fetch_prem1h.py SHARD NSHARDS"""
import io, os, sys, time; HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE); os.environ.setdefault("DATA", "data/new"); os.chdir(HERE)
from concurrent.futures import ThreadPoolExecutor
import numpy as np, engine as E
from fetch import listing, get
import zipfile
O = "data/prem1h"; os.makedirs(O, exist_ok=True); T0 = 1577836800000; H = 3600000; FIRST = "2021-01"
def keys(s): return [k for k in listing(f"data/futures/um/monthly/premiumIndexKlines/{s}/1h/") if k.endswith(".zip") and k[-11:-4] >= FIRST]
def bars(a):
    i, k = a; r = get(k); r = r if r[:4] == b"open" or r[:1].isdigit() else zipfile.ZipFile(io.BytesIO(r)).read(zipfile.ZipFile(io.BytesIO(r)).namelist()[0]); L = [x.split(",", 5)[:5] for x in r.decode().splitlines() if x[:1].isdigit()]
    if not L: return None
    t = np.array([int(x[0]) for x in L]); t = np.where(t > 10 ** 14, t // 1000, t); v = np.array([[float(y or "nan") for y in x[1:]] for x in L], np.float32); return ((t - T0) // H).astype(np.int32), np.full(len(t), i, np.int16), v
if __name__ == "__main__":
    q, n = int(sys.argv[1]), int(sys.argv[2]); t = time.time(); S = np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]; mine = [(i, s) for i, s in enumerate(S) if s not in E.NOT_CRYPTO][q::n]
    with ThreadPoolExecutor(24) as P:
        J = [(i, k) for (i, _), ks in zip(mine, P.map(lambda a: keys(a[1]), mine)) for k in ks]; print(q, len(mine), "coins", len(J), "files", round(time.time() - t), "s", flush=True); out = [x for x in P.map(bars, J) if x is not None]
    np.savez(f"{O}/{q}.npz", k=np.concatenate([x[0] for x in out]), i=np.concatenate([x[1] for x in out]), v=np.concatenate([x[2] for x in out])); print(q, sum(len(x[0]) for x in out), "bars", round(time.time() - t), "s", flush=True)
