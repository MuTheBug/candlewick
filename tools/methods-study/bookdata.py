# What every method says about every coin at each daily close (00:00 UTC), read on daily and 4h bars
# in three sizes, for the daily-book tests.
#   python3 bookdata.py <panel dir> <funding dir> <out file> [processes]
# Writes <out>.npy, float16 [days since 2020-01-01, coins, readings], and <out>.txt, their names.
import os, sys, time, zlib
from multiprocessing import Pool
import numpy as np
import bars, methods

panel, fund, out = sys.argv[1:4]
procs = int(sys.argv[4]) if len(sys.argv) > 4 else 4
P = bars.open_panel(panel); ND = 60624 // 24; MK = {}


def readings(H):
    names, cols = [], []
    for tf in (24, 4):
        B = bars.Bars(H, tf); X = methods.Ctx(B, H, {z: MK[tf][z][B.hour // tf] for z in range(3)})
        e = np.arange(24 // tf - 1, B.n, 24 // tf)                  # the bar closing each day
        for z in range(3):
            _, st = methods.signals(X, z)
            for k, v in st.items():
                names.append(f'{k}|{tf}h|{methods.SIZES[z]}'); cols.append(np.nan_to_num(v[e]))
        names.append(f'delta_z|{tf}h|medium'); cols.append(np.clip(np.nan_to_num(X.z[e]), -4, 4))
    return names, np.array(cols, dtype=np.float32).T


def one(j):
    H = bars.Hours(panel, fund, j)
    if H.n == 0 or not (H.roll >= 300e6).any():
        return None
    n, x = readings(H)
    return j, H.a // 24, n, x.astype(np.float16)


if __name__ == '__main__':
    t = time.time()
    for q in (24, 4):
        MK[q] = methods.dow_market(panel, fund, q)
    names = one(P['syms'].index('BTCUSDT'))[2]
    a = np.lib.format.open_memmap(out + '.npy', 'w+', np.float16, (ND, len(P['syms']), len(names)))
    js = sorted(range(len(P['syms'])), key=lambda j: zlib.crc32(str(j).encode())); k = 0
    with Pool(procs) as pool:
        for r in pool.imap_unordered(one, js, chunksize=2):
            if r is not None:
                j, d0, _, x = r; m = min(len(x), ND - d0); a[d0:d0 + m, j] = x[:m]; k += 1
    a.flush(); open(out + '.txt', 'w').write('\n'.join(names) + '\n')
    print(f'{k} coins, {len(names)} readings, {time.time() - t:.0f}s')
