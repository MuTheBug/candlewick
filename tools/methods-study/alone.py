# Every setup of the twelve methods, on every coin, traded four ways, next to its control.
#   python3 alone.py <panel dir> <funding dir> <hours per bar: 1, 4 or 24> <out dir> [processes]
# Writes alone<tf>.npy: [variant, month, side, EMA200 side (none, with, against), top-20 coin,
# real|control, field] and alone<tf>.txt, the variants in order (method, setup, size, exit).
# Fields: trades, R (capped to [-3, 10]), its square, wins, uncapped R, bars held.
import os, sys, time, zlib
from multiprocessing import Pool
import numpy as np
import bars, methods
from core import simulate

panel, fund = sys.argv[1:3]
tf = int(sys.argv[3]); out = sys.argv[4]
procs = int(sys.argv[5]) if len(sys.argv) > 5 else 4
EXITS = ('own target', '2R', 'trail', 'method exit')
P = bars.open_panel(panel)
VARS = [(m, s, z, e) for z in range(3) for m in methods.METHODS for s in methods.METHODS[m] for e in range(4)
        if not (m == 'Market profile' and z == 2)]
SPAN = {1: 720, 4: 180, 24: 30}[tf]
MK = None


def one(j):
    H = bars.Hours(panel, fund, j)
    if H.n == 0 or not (H.roll >= bars.MIN_30D).any():
        return None
    B = bars.Bars(H, tf)
    X = methods.Ctx(B, H, {z: MK[z][B.hour // tf] for z in range(3)})
    return coin_cells(B, X)


def coin_cells(B, X):
    cells = np.zeros((len(VARS), 84, 2, 3, 2, 2, 6), np.float64); v = 0; log = np.zeros((0, 5))
    for z in range(3):
        S, _ = methods.signals(X, z)
        for m, nm, L, xs in S:
            for e in range(4):
                assert VARS[v][:2] == (m, nm)
                simulate(B.o, B.h, B.l, B.c, X.at, B.FA, B.FM, B.liq, B.top, X.side200, B.month, *L, e, xs, 1.0, SPAN,
                         zlib.crc32(f'{B.sym} {v}'.encode()), cells[v], log)
                v += 1
    nz = np.nonzero(cells.reshape(-1))[0]
    return nz, cells.reshape(-1)[nz]


if __name__ == '__main__':
    os.makedirs(out, exist_ok=True)
    MK = methods.dow_market(panel, fund, tf)
    one(P['syms'].index('BTCUSDT'))                      # compile before forking
    js = sorted(range(len(P['syms'])), key=lambda j: zlib.crc32(str(j).encode()))
    tot = np.zeros((len(VARS), 84, 2, 3, 2, 2, 6)); t = time.time(); k = 0
    with Pool(procs) as pool:
        for r in pool.imap_unordered(one, js, chunksize=2):
            if r is not None:
                np.add.at(tot.reshape(-1), r[0], r[1]); k += 1
    np.save(f'{out}/alone{tf}.npy', tot.astype(np.float32))
    open(f'{out}/alone{tf}.txt', 'w').write('\n'.join('\t'.join((m, s, methods.SIZES[z], EXITS[e])) for m, s, z, e in VARS) + '\n')
    print(f'{tf}h: {k} coins, {len(VARS)} variants, {tot[..., 0, 0].sum():.0f} trades, {time.time() - t:.0f}s')
