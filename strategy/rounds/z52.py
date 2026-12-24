# fifteenth search: the order book. Binance keeps snapshots since 2023 (every 30 seconds: money resting within 1% to 5% of the price). For every coin and hour: the mean of the hour and of its last 5 minutes.
# usage: UNI=all [DATA=data/new END=2026-12-22] z52.py get FROM TO [least=1.0e6] [coins=400] [procs=3]   -> data/book/<month>.npz: day, sym, v [n, 24 hours, 2, 10 levels]
import io, os, sys, time, zipfile
import numpy as np, pandas as pd
from concurrent.futures import ThreadPoolExecutor
LV = np.array([-5, -4, -3, -2, -1, 1, 2, 3, 4, 5]); HOME = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "data", "book"); URL = "https://data.binance.vision/data/futures/um/daily/bookDepth"
def parse(raw):      # one day's file -> [24, 2, 10]
    import pyarrow as pa, pyarrow.csv as pc
    z = zipfile.ZipFile(io.BytesIO(raw)); t = pc.read_csv(io.BytesIO(z.read(z.namelist()[0])), read_options=pc.ReadOptions(use_threads=False), convert_options=pc.ConvertOptions(column_types={"percentage": pa.float64(), "notional": pa.float64(), "timestamp": pa.string()}, include_columns=["timestamp", "percentage", "notional"]))
    s = np.frombuffer(b"".join(x[11:19].encode() for x in t["timestamp"].to_pylist()), np.uint8).reshape(-1, 8).astype(np.int32) - 48; sec = (s[:, 0] * 10 + s[:, 1]) * 3600 + (s[:, 3] * 10 + s[:, 4]) * 60 + s[:, 6] * 10 + s[:, 7]; p = t["percentage"].to_numpy(); v = t["notional"].to_numpy(); j = np.searchsorted(LV, p); ok = (j < 10) & (LV[np.minimum(j, 9)] == p); h = sec // 3600; late = sec % 3600 >= 3300; o = np.empty((24, 2, 10), np.float32)
    for q, w in enumerate((ok, ok & late)): ix = h[w] * 10 + j[w]; c = np.bincount(ix, minlength=240); o[:, q] = np.where(c > 0, np.bincount(ix, v[w], minlength=240) / np.maximum(c, 1), np.nan).reshape(24, 10)
    return o
_s = None
def one(x):
    import requests
    global _s
    if _s is None: _s = requests.Session(); _s.mount("https://", requests.adapters.HTTPAdapter(pool_maxsize=32))
    s, d = x
    for k in range(4):
        try:
            r = _s.get(f"{URL}/{s}/{s}-bookDepth-{d}.zip", timeout=40)
            if r.status_code == 404: return None
            r.raise_for_status(); return parse(r.content)
        except Exception as e: time.sleep(1 + k)
    return "err"
def some(J):
    with ThreadPoolExecutor(16) as ex: return list(ex.map(one, J))
if __name__ == "__main__":
    kv = dict(a.split("=") for a in sys.argv[4:]); a, b = sys.argv[2:4]; os.makedirs(HOME, exist_ok=True); import second_trade as ST; from multiprocessing import get_context
    G = ST.grid(os.environ.get("END", "2024-01-01")); live = G["U"] & (G["adv"] >= float(kv.get("least", 1e6))); t0 = time.time(); syms = list(G["syms"]); T = G["t"]; del G
    with get_context("fork").Pool(int(kv.get("procs", 3))) as P:
        for m in pd.period_range(a, pd.Timestamp(b) - pd.Timedelta(days=1), freq="M"):
            f = f"{HOME}/{m}.npz"
            if os.path.exists(f): continue
            J = []; d0 = max(pd.Timestamp(a), m.start_time); d1 = min(pd.Timestamp(b), (m + 1).start_time)
            for d in pd.date_range(d0, d1, inclusive="left"): k = (T >= d) & (T < d + pd.Timedelta(days=2)); J += [(syms[i], str(d.date())) for i in np.where(live[k].any(0))[0]]
            if "coins" in kv: pick = set(np.random.default_rng(1).permutation(sorted({s for s, _ in J}))[:int(kv["coins"])]); J = [x for x in J if x[0] in pick]
            R = [r for o in P.imap(some, [J[i:i + 64] for i in range(0, len(J), 64)]) for r in o]; ok = [i for i, r in enumerate(R) if isinstance(r, np.ndarray)]
            np.savez_compressed(f, day=np.array([J[i][1] for i in ok]), sym=np.array([J[i][0] for i in ok]), v=np.array([R[i] for i in ok])); print(m, len(J), "wanted", len(ok), "got", sum(isinstance(r, str) for r in R), "errors", round(time.time() - t0), "s", flush=True)
