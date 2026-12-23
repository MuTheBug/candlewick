"""The minutes after each decision: for every coin-month the app may trade, high, low and close of the 240 minutes from each 4-hour mark -> data/lim/<SYM>_<YYYY-MM>.npz: x [decisions, 240, 3] float32 (NaN without trades), tick (the finest step of the month's prices)
usage: fetch_after.py SHARD NSHARDS FROM TO      (months, TO not included; can be resumed)
       UNI=wide fetch_after.py SHARD NSHARDS FROM TO      (the 200 most traded over $3M a day; all: 400 over $1M)
       fetch_after.py days FROM TO               (a month without a monthly file yet, from its daily files; with DATA=data/new)"""
import io, os, sys, time, zipfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np, pandas as pd, tails as TL
from fetch import S, B
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")
def wanted(a, b):      # in the top 100 on a day of the month, the one before or the one after it, or in the daily book
    G = TL.load(str(pd.Timestamp(b).date()), *TL.UNIS[os.environ.get("UNI", "")]); d = pd.DatetimeIndex(G["t"][23::24]) - pd.Timedelta(days=1); U = pd.DataFrame(G["U"][23::24], index=d, columns=G["syms"]); M = U.groupby(d.strftime("%Y-%m")).any(); M = M | M.shift(1, fill_value=False) | M.shift(-1, fill_value=False)
    z = np.load(f"{TL.D}/u8_w.npz", allow_pickle=True); q = pd.DataFrame(z["W"] != 0, index=pd.DatetimeIndex(z["dates"]) + pd.Timedelta(days=1), columns=z["syms"]); q = q.groupby(q.index.strftime("%Y-%m")).any(); q = q | q.shift(1, fill_value=False); W = M.reindex(columns=z["syms"], fill_value=False) | q.reindex(M.index, fill_value=False); W = W[(W.index >= a) & (W.index < b)]; return [(s, m) for m in W.index for s in W.columns[W.loc[m]]]
def tick(p):      # the finest step that all prices are multiples of
    p = p[np.isfinite(p) & (p > 0)]
    for d in range(0, 11):
        q = p * 10. ** d; r = np.round(q)
        if np.abs(q - r).max() < 1e-4 * max(1., 1e-9 * q.max()):
            for k in (5, 2):
                if d and np.all(r % k == 0): return k / 10. ** d
            return 1 / 10. ** d
    return 1e-10
def one(a):
    s, m = a; f = f"{D}/lim/{s}_{m}.npz"
    if os.path.exists(f): return 0
    for n in range(4):
        try:
            r = S.get(f"{B}/data/futures/um/monthly/klines/{s}/1m/{s}-1m-{m}.zip", timeout=90)
            if r.status_code == 404: return 404
            r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); raw = z.read(z.namelist()[0]); x = pd.read_csv(io.BytesIO(raw), header=0 if raw[:4] == b"open" else None, names=["t", "o", "h", "l", "c", "v", "ct", "qv", "n", "tbv", "tbqv", "x"], usecols=["t", "h", "l", "c", "qv"]); x = x[x.qv > 0]
            if not len(x): return 404
            T = pd.Period(m).days_in_month * 1440; i = ((x.t.values - pd.Timestamp(m + "-01").value // 10 ** 6) // 60000).astype(int); k = (i >= 0) & (i < T); v = x[["h", "l", "c"]].values.astype(float); o = np.full((T, 3), np.nan, np.float32); o[i[k]] = v[k]; np.savez(f + ".tmp.npz", x=o.reshape(T // 240, 240, 3), tick=tick(v.ravel())); os.replace(f + ".tmp.npz", f); return 1
        except Exception as e: err = repr(e); time.sleep(1 + n)
    return f"{s} {m} {err[:120]}"
def days(s, m, L):
    x = []
    for d in L:
        for n in range(4):
            try:
                r = S.get(f"{B}/data/futures/um/daily/klines/{s}/1m/{s}-1m-{d}.zip", timeout=60)
                if r.status_code != 404: r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); raw = z.read(z.namelist()[0]); x.append(pd.read_csv(io.BytesIO(raw), header=0 if raw[:4] == b"open" else None, names=["t", "o", "h", "l", "c", "v", "ct", "qv", "n", "tbv", "tbqv", "x"], usecols=["t", "h", "l", "c", "qv"]))
                break
            except Exception: time.sleep(1 + n)
    if not x: return 0
    x = pd.concat(x); x = x[x.qv > 0]; T = len(L) * 1440; i = ((x.t.values - pd.Timestamp(m + "-01").value // 10 ** 6) // 60000).astype(int); k = (i >= 0) & (i < T); v = x[["h", "l", "c"]].values.astype(float); o = np.full((T, 3), np.nan, np.float32); o[i[k]] = v[k]; np.savez(f"{D}/lim/{s}_{m}.npz", x=o.reshape(T // 240, 240, 3), tick=tick(v.ravel())); return 1
if __name__ == "__main__":
    if sys.argv[1] == "days":
        a, b = sys.argv[2:4]; m = a[:7]; L = [str(d.date()) for d in pd.date_range(a, b)]; G = TL.load(str((pd.Timestamp(b) + pd.Timedelta(days=1)).date())); k = G["t"] >= pd.Timestamp(a) - pd.Timedelta(days=2); z = np.load(f"{TL.D}/u8_w.npz", allow_pickle=True); q = pd.DatetimeIndex(z["dates"]) >= pd.Timestamp(a) - pd.Timedelta(days=2); C = sorted(set(G["syms"][G["U"][k].any(0)]) | set(z["syms"][(z["W"][q] != 0).any(0)]))
        with ThreadPoolExecutor(12) as ex: print(len(C), "coins,", sum(ex.map(lambda s: days(s, m, L), C)), "read"); sys.exit()
    i, n, a, b = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3], sys.argv[4]; os.makedirs(f"{D}/lim", exist_ok=True); L = wanted(a, b)[i::n]; t = time.time()
    with ThreadPoolExecutor(6) as ex: R = list(ex.map(one, L))
    print(i, len(L), "wanted", sum(r == 1 for r in R), "read", sum(r == 0 for r in R), "there already", sum(r == 404 for r in R), "not in the archive", [r for r in R if isinstance(r, str)][:3], round(time.time() - t), "s", flush=True)
