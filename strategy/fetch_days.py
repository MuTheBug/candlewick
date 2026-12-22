"""The month that has no monthly files yet: daily 1h candles + premium index of the live coins -> data/new/{raw,fund}/, older rows taken over from data/.
Funding is not published by day, so it is worked out from the premium index by Binance's own formula. usage: fetch_days.py SHARD NSHARDS LAST_DAY | check"""
import os, sys, io, zipfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np, pandas as pd, fetch as F
D, N = F.D, F.D + "/new"; H = 3600_000
def day(sym, kind, d):
    b = "1m" if kind[0] == "p" else "1h"; r = F.S.get(f"{F.B}/data/futures/um/daily/{kind}/{sym}/{b}/{sym}-{b}-{d}.zip", timeout=60)
    if r.status_code == 404: return None
    r.raise_for_status(); z = zipfile.ZipFile(io.BytesIO(r.content)); return F.klines(z.read(z.namelist()[0]))    # the zip's own checksum is verified on read
def rates(p, hrs, t0, t1):   # p: minute premium closes. Mean over the interval, later minutes weigh more; + clamp(interest - mean, +-0.05%); all scaled to the interval
    s = pd.Series(p.c.values.astype(float), index=p.t.values); s = s[~s.index.duplicated()].sort_index(); o = []
    for t in range(t0, t1 + 1, hrs * H):
        x = s.loc[t - hrs * H:t - 1]
        if len(x): m = np.average(x, weights=np.arange(1, len(x) + 1)); o.append((t, hrs, (m + np.clip(1e-4 - m, -5e-4, 5e-4)) * hrs / 8))
    return pd.DataFrame(o, columns=["t", "hrs", "rate"])
def one(sym, days, ex):
    k = [x for x in ex.map(lambda d: day(sym, "klines", d), days) if x is not None]; p = [x for x in ex.map(lambda d: day(sym, "premiumIndexKlines", d), days) if x is not None]; old = pd.read_parquet(f"{D}/raw/{sym}.parquet")
    pd.concat([old] + k).drop_duplicates("t").sort_values("t").to_parquet(f"{N}/raw/{sym}.parquet"); f = f"{D}/fund/{sym}.parquet"
    if p and os.path.exists(f): o = pd.read_parquet(f); t0 = pd.Timestamp(days[0]).value // 10**6; q = rates(pd.concat(p), int(o.hrs.iloc[-1]), t0, t0 + len(days) * 24 * H); q = q[q.t < t0 + len(days) * 24 * H]; pd.concat([o, q]).to_parquet(f"{N}/fund/{sym}.parquet")
if __name__ == "__main__":
    z = np.load(f"{D}/panel.npz", allow_pickle=True); v = np.nan_to_num(z["qv"][-30:]).mean(0) * np.isfinite(z["close"][-1]); top = [z["syms"][i] for i in np.argsort(-v)[:300] if v[i] > 0]; ex = ThreadPoolExecutor(20)
    if sys.argv[1] == "check":
        days = [f"2026-11-{d:02d}" for d in range(16, 31)]; t0 = pd.Timestamp(days[0]).value // 10**6
        for s in [top[i] for i in (0, 1, 5, 20, 40, 60, 90, 120)]:
            p = [x for x in ex.map(lambda d: day(s, "premiumIndexKlines", d), days) if x is not None]; o = pd.read_parquet(f"{D}/fund/{s}.parquet"); o["t"] = o.t // 60000 * 60000; q = rates(pd.concat(p), int(o.hrs.iloc[-1]), t0 + 24 * H, t0 + 14 * 24 * H).merge(o, on="t")
            print(f"{s:14s} n {len(q):3d} corr {np.corrcoef(q.rate_x, q.rate_y)[0, 1]:.3f} mean real {q.rate_y.mean():+.5%} worked out {q.rate_x.mean():+.5%} mean gap {(q.rate_x - q.rate_y).abs().mean():.5%}")
    else:
        i, n = int(sys.argv[1]), int(sys.argv[2]); days = [str(d.date()) for d in pd.date_range("2026-12-01", sys.argv[3])]; [os.makedirs(f"{N}/{q}", exist_ok=True) for q in ("raw", "fund")]; bad = 0
        for s in top[i::n]:
            if os.path.exists(f"{N}/raw/{s}.parquet"): continue
            try: one(s, days, ex)
            except Exception as e: bad += 1; print("FAIL", s, repr(e)[:150], flush=True)
        print("shard", i, "done, failures", bad)
