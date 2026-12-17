# Aligns every symbol's 1h bars on one hourly grid: panel/<field>.npy, shape (hours, symbols), float32, NaN = no bar.
import sys, os, glob, numpy as np
src, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
files = sorted(glob.glob(os.path.join(src, "*.npz")))
syms, data = [], []
t0 = None; t1 = None
for f in files:
    z = np.load(f)
    t, v = z["t"].astype(np.int64), z["v"]
    if len(t) < 24 * 10: continue
    # Drop the dead tail after a delisting: bars with no volume at the end.
    alive = np.nonzero(v[:, 4] > 0)[0]
    if len(alive) == 0: continue
    t, v = t[: alive[-1] + 1], v[: alive[-1] + 1]
    syms.append(os.path.basename(f)[:-4]); data.append((t, v))
    t0 = t[0] if t0 is None else min(t0, t[0]); t1 = t[-1] if t1 is None else max(t1, t[-1])
t0 = t0 // 3600 * 3600
H = int((t1 - t0) // 3600) + 1
names = ["o", "h", "l", "c", "qv", "trades", "tbq"]
arrs = {n: np.full((H, len(syms)), np.nan, dtype=np.float32) for n in names}
for j, (t, v) in enumerate(data):
    idx = ((t - t0) // 3600).astype(np.int64)
    for k, n in enumerate(names):
        arrs[n][idx, j] = v[:, k]
for n in names: np.save(os.path.join(out, n + ".npy"), arrs[n])
np.save(os.path.join(out, "t.npy"), t0 + 3600 * np.arange(H, dtype=np.int64))
open(os.path.join(out, "symbols.txt"), "w").write("\n".join(syms))
print("symbols", len(syms), "hours", H, "from", t0)
