"""Turn per-symbol hourly files into aligned daily panels (T days x N symbols), no look-ahead.

Day d row holds what is known at 00:00 UTC ending day d. Trades fill one hour later (exec price =
close of the 00:00-01:00 bar of day d+1) and are held exec-to-exec, paying funding stamped in between.
"""
import glob, os
from concurrent.futures import ProcessPoolExecutor
import numpy as np, pandas as pd

D = os.environ.get("DATA") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")   # DATA: another data folder
H, DAY = 3600_000, 86400_000
T0 = pd.Timestamp("2020-01-01").value // 10**6
T1 = pd.Timestamp(os.environ.get("END", "2026-12-01")).value // 10**6
ND = (T1 - T0) // DAY

def one(sym):
    k = pd.read_parquet(f"{D}/raw/{sym}.parquet")
    k = k[(k.t >= T0) & (k.t < T1) & (k.qv > 0)]
    if len(k) < 24 * 5: return None
    nh = ND * 24
    ix = ((k.t.values - T0) // H).astype(int)
    def hourly(c):
        a = np.full(nh, np.nan); a[ix] = k[c].values.astype(float); return a.reshape(ND, 24)
    c, h, l, q, b = (hourly(x) for x in ("c", "h", "l", "qv", "tbqv"))
    live = np.isfinite(c).sum(1)
    out = {}
    with np.errstate(all="ignore"):
        cf = pd.DataFrame(c).ffill(axis=1).values          # last trade within the day only
        out["close"] = np.where(live >= 12, cf[:, -1], np.nan)
        out["high"], out["low"] = np.fmax.reduce(h, axis=1), np.fmin.reduce(l, axis=1)
        out["qv"], out["tbqv"] = np.nansum(q, 1), np.nansum(b, 1)
        flat = np.log(pd.Series(c.ravel()).ffill(limit=6)).diff().values.reshape(ND, 24)
        out["rv"] = np.sqrt(np.nansum(flat ** 2, 1))       # realised daily vol from hourly returns
        out["ret_last4h"] = np.nansum(flat[:, -4:], 1)
        ex = np.full(ND, np.nan); ex[:-1] = c[1:, 0]
        out["exec"] = ex
        out["last"] = cf[:, -1]                            # exit price if the contract stops trading
        hx = np.full((ND, 24), np.nan); hx[:-1, :23] = c[1:, 1:]; hx[:-2, 23] = c[2:, 0]
        out["path"] = hx                                   # hourly marks 02:00..01:00 after exec
    fund = np.zeros(ND); fsig = np.zeros(ND); fp = f"{D}/fund/{sym}.parquet"; has = False
    if os.path.exists(fp):
        f = pd.read_parquet(fp); t = (f.t.values // 60000) * 60000; r = f.rate.values.astype(float)
        m = (t >= T0) & (t < T1); t, r = t[m], r[m]; has = len(t) > 0
        # paid while holding row d: stamps in (d+1 01:00, d+2 01:00]
        d = (t - T0 - H - 1) // DAY - 1; g = d >= 0; np.add.at(fund, d[g], r[g])
        # known at decision time for row d: stamps in (d 00:00, d+1 00:00)  (the 00:00 stamp itself is excluded)
        d = (t - T0) // DAY; np.add.at(fsig, d, r)
    out["fund"], out["fsig"] = fund, (fsig if has else np.full(ND, np.nan))
    return sym, out

if __name__ == "__main__":
    syms = sorted(os.path.basename(p)[:-8] for p in glob.glob(f"{D}/raw/*.parquet"))
    with ProcessPoolExecutor(4) as ex:
        res = [r for r in ex.map(one, syms, chunksize=8) if r]
    P = {k: np.stack([r[1][k] for r in res], 1).astype(np.float32 if k == "path" else np.float64) for k in res[0][1]}
    np.savez(f"{D}/panel.npz", syms=np.array([r[0] for r in res]),
             dates=pd.date_range("2020-01-01", periods=ND).values, **P)
    print(P["close"].shape, "live per year-end:", {y: int(np.isfinite(P["close"][(pd.Timestamp(f"{y}-12-30") - pd.Timestamp("2020-01-01")).days if y < 2026 else -2]).sum()) for y in range(2020, 2027)})
