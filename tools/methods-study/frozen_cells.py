# The twelve frozen 4h choices (one per method, chosen on 2020-23, the failures included) as the scan
# would see them: trades by coin and month, in library_scan's format, for scan_pool.py.
#   python3 frozen_cells.py <panel dir> <funding dir> <out dir> [processes]     ->  frz4.npy, frz24.npy, names
import json, os, sys, time, zlib
from multiprocessing import Pool
import numpy as np
import bars, methods
from core import simulate

panel, fund, out = sys.argv[1:4]; procs = int(sys.argv[4]) if len(sys.argv) > 4 else 4
Z = [x for x in json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'frozen.json')))['alone'] if x['tf'] == 4]
EXIT = {'own target': 0, '2R': 1, 'trail': 2, 'method exit': 3}
P = bars.open_panel(panel); MK = {}


def one(j):
    H = bars.Hours(panel, fund, j)
    if H.n == 0 or not (H.roll >= bars.MIN_30D).any(): return j, None
    H.fcum = np.zeros_like(H.fcum)                       # funding is left out, as in library_scan
    r = np.zeros((2, len(Z), 84, 6))
    for q, tf in enumerate((4, 24)):
        B = bars.Bars(H, tf); X = methods.Ctx(B, H, {z: MK[tf][z][B.hour // tf] for z in range(3)}); S = {}
        for k, x in enumerate(Z):
            m, s, size, e = x['name']; z = methods.SIZES.index(size)
            if (m, z) not in S: S[(m, z)] = {(a, b): (L, y) for a, b, L, y in methods.signals(X, z, only=(m,))[0]}
            L, xs = S[(m, z)][(m, s)]
            if x['filter'] == 'with EMA200': g = X.side200[L[0]] == L[1]; L = [v[g] for v in L]
            log = np.zeros((len(L[0]) + 1, 5)); cells = np.zeros((84, 2, 3, 2, 2, 6))
            n = simulate(B.o, B.h, B.l, B.c, X.at, B.FA, B.FM, B.liq, B.top, X.side200, B.month, *L, EXIT[e], xs, 1.0, 30, 1, cells, log)
            g = log[:n]; mo = B.month[g[:, 0].astype(int)]; R = np.clip(g[:, 2], -3, 10); up = g[:, 1] > 0
            for f, w in enumerate((np.ones(n), R, R * R, up * 1.0, up * R, (R > 0) * 1.0)): r[q, k, :, f] = np.bincount(mo, w, 84)[:84]
    return j, r


if __name__ == '__main__':
    t = time.time()
    for tf in (4, 24): MK[tf] = methods.dow_market(panel, fund, tf)
    one(P['syms'].index('BTCUSDT')); a = np.zeros((2, len(Z), len(P['syms']), 84, 6), np.float32)
    js = sorted(range(len(P['syms'])), key=lambda j: zlib.crc32(str(j).encode()))
    with Pool(procs) as pool:
        for j, r in pool.imap_unordered(one, js, chunksize=2):
            if r is not None: a[:, :, j] = r
    for q, tf in enumerate((4, 24)):
        np.save(f'{out}/frz{tf}.npy', a[q]); open(f'{out}/frz{tf}.names.txt', 'w').write(''.join(f'{" / ".join(x["name"])}{" + EMA200" if x["filter"] == "with EMA200" else ""}\t1\n' for x in Z))
    print(f'{a[0, ..., 0].sum():.0f} trades on 4h, {a[1, ..., 0].sum():.0f} on daily bars, {time.time() - t:.0f}s')
