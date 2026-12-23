"""The month without monthly files yet, by day: minute candles -> data/m5/<SYM>_2026-12.npy as fetch_minutes.py makes them, 4-hour premium -> data/new/prem4.npy (the older rows copied). usage: fetch_december.py minutes|premium LAST_DAY"""
import io, os, sys, time, zipfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np, pandas as pd, fetch_minutes as FM
from fetch import S, B, D
M = "2026-12"; days = [str(d.date()) for d in pd.date_range(M + "-01", sys.argv[2])] if len(sys.argv) > 2 else []
def get(kind, s, iv, d):
    for n in range(4):
        try:
            r = S.get(f"{B}/data/futures/um/daily/{kind}/{s}/{iv}/{s}-{iv}-{d}.zip", timeout=60)
            if r.status_code == 404: return None
            r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); raw = z.read(z.namelist()[0]); return pd.read_csv(io.BytesIO(raw), header=0 if raw[:4] == b"open" else None, names=["t", "o", "h", "l", "c", "v", "ct", "qv", "n", "tbv", "tbqv", "x"])
        except Exception as e: err = e; time.sleep(1 + n)
    raise err
def month(s):
    x = [q for q in (get("klines", s, "1m", d) for d in days) if q is not None]
    if not x: return 0
    o = FM.rows(pd.concat(x)[["t", "h", "l", "c", "qv", "tbqv"]], M); (np.save(f"{D}/m5/{s}_{M}.npy", o) if o is not None else None); return len(x)
if __name__ == "__main__":
    t = time.time(); syms = np.load(f"{D}/panel.npz", allow_pickle=True)["syms"]
    with ThreadPoolExecutor(16) as ex:
        if sys.argv[1] == "minutes":
            c = np.load(f"{D}/new/h_c.npy", mmap_mode="r"); L = [syms[i] for i in np.where(np.isfinite(c[-20 * 24:]).any(0))[0]]; n = list(ex.map(month, L)); print(len(L), "coins", sum(n), "days", round(time.time() - t), "s")
        else:
            c = np.load(f"{D}/new/h_c.npy", mmap_mode="r"); old = np.load(f"{D}/prem4.npy", mmap_mode="r"); o = np.full((len(c) // 4, old.shape[1]), np.nan, np.float32); o[: len(old)] = old; L = np.where(np.isfinite(c[-20 * 24:]).any(0))[0]; T0 = pd.Timestamp("2020-01-01").value // 10 ** 6
            def one(i):
                for d in days:
                    q = get("premiumIndexKlines", syms[i], "4h", d)
                    if q is not None: k = ((q.t.values - T0) // (4 * 3600_000)).astype(int); m = k < len(o); o[k[m], i] = q[["o", "h", "l", "c"]].values.astype(float).mean(1)[m]
            list(ex.map(one, L)); np.save(f"{D}/new/prem4.npy", o); print(len(L), "coins, share of 4-hour premiums there, by day:", np.isfinite(o[-21 * 6:][:, L]).mean(1).reshape(-1, 6).mean(1).round(2), round(time.time() - t), "s")
