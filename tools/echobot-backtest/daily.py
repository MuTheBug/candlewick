# Hourly panel -> daily UTC bars (open, high, low, close, quote volume) and daily funding sums.
import sys, os, numpy as np, pandas as pd
P, FD, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
t = np.load(f"{P}/t.npy"); syms = open(f"{P}/symbols.txt").read().split()
day = (t // 86400).astype(np.int64)
d0, d1 = day[0], day[-1]
D = d1 - d0 + 1
idx = pd.to_datetime((d0 + np.arange(D)) * 86400, unit="s", utc=True)
out = {}
for name in ["o", "h", "l", "c", "qv"]:
    a = np.load(f"{P}/{name}.npy", mmap_mode="r")
    res = np.full((D, a.shape[1]), np.nan, dtype=np.float64)
    for k in range(D):
        sl = slice(k * 24, (k + 1) * 24)
        x = np.asarray(a[sl], dtype=np.float64)
        if name == "o":
            # first valid open of the day
            m = np.isfinite(x); first = np.where(m.any(0), m.argmax(0), -1)
            res[k] = np.where(first >= 0, x[np.clip(first, 0, 23), np.arange(x.shape[1])], np.nan)
        elif name == "c":
            m = np.isfinite(x); last = np.where(m.any(0), 23 - m[::-1].argmax(0), -1)
            res[k] = np.where(last >= 0, x[np.clip(last, 0, 23), np.arange(x.shape[1])], np.nan)
        elif name == "h":
            with np.errstate(all="ignore"): res[k] = np.where(np.isfinite(x).any(0), np.nanmax(np.where(np.isfinite(x), x, -np.inf), 0), np.nan)
        elif name == "l":
            with np.errstate(all="ignore"): res[k] = np.where(np.isfinite(x).any(0), np.nanmin(np.where(np.isfinite(x), x, np.inf), 0), np.nan)
        else:
            res[k] = np.where(np.isfinite(x).any(0), np.nansum(np.nan_to_num(x), 0), np.nan)
    assert t[0] % 86400 == 0
    out[name] = pd.DataFrame(res, index=idx, columns=[s[:-4] if s.endswith("USDT") else s for s in syms])
# A day whose last hourly bar is not 23:00 is a partial day (listing/delisting); keep it (the close is real).
F = pd.DataFrame(0.0, index=idx, columns=out["c"].columns)
nf = 0
for s in syms:
    f = f"{FD}/{s}.npz"
    b = s[:-4] if s.endswith("USDT") else s
    if not os.path.exists(f): continue
    z = np.load(f); tt, r = z["t"], z["r"]
    if len(tt) == 0: continue
    dd = pd.to_datetime((tt // 86400) * 86400, unit="s", utc=True)
    ser = pd.Series(r, index=dd).groupby(level=0).sum()
    F[b] = ser.reindex(idx).fillna(0.0).to_numpy(); nf += 1
for k, v in out.items(): v.to_pickle(f"{OUT}/{k}.pkl")
F.to_pickle(f"{OUT}/funding.pkl")
print("days", D, idx[0].date(), idx[-1].date(), "symbols", len(syms), "funding files", nf)
