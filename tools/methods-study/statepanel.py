# The side each method takes on every bar (+1, 0, -1), for every coin, in three sizes: the input for
# pairs.py. Slowly fading readings (recent signals) count while they last.
#   python3 statepanel.py <panel dir> <funding dir> <hours per bar> <out prefix> [processes]
# Writes <out>.npy int8 [bar since 2020, coin, state], <out>.txt names, <out>_px.npz (close-to-close
# return, funding per bar, volume rank, liquid) for the same grid.
import sys, time, zlib
from multiprocessing import Pool
import numpy as np
import bars, methods

panel, fund = sys.argv[1:3]; tf = int(sys.argv[3]); out = sys.argv[4]
procs = int(sys.argv[5]) if len(sys.argv) > 5 else 4
P = bars.open_panel(panel); NB = 60624 // tf; MK = {}
SKIP = ('dow_market',)


def states(H):
    B = bars.Bars(H, tf); X = methods.Ctx(B, H, {z: MK[tf][z][B.hour // tf] for z in range(3)}); nm, col = [], []
    for z in range(3):
        for k, v in methods.signals(X, z)[1].items():
            if k in SKIP: continue
            if k == 'fork_place': v = np.where(np.abs(v) < 1e-9, 0, v)
            nm.append(f'{k}|{methods.SIZES[z]}'); col.append(np.sign(np.nan_to_num(v)))
    for n in (5, 10, 20, 40, 80):                       # plain momentum for reference
        r = np.zeros(B.n); r[n:] = np.sign(B.c[n:] - B.c[:-n]); nm.append(f'momentum{n}'); col.append(r)
    nm.append('ema200'); col.append(X.side200.astype(float))
    return B, X, nm, np.array(col, dtype=np.int8).T


def one(j):
    H = bars.Hours(panel, fund, j)
    if H.n == 0 or not (H.roll >= bars.MIN_30D).any():
        return None
    B, X, nm, S = states(H)
    r = np.zeros(B.n); r[1:] = B.c[1:] / B.c[:-1] - 1
    e = np.arange(1, B.n + 1) * tf; f = np.zeros(B.n)
    f[:] = (H.fcum[e] - H.fcum[e - tf]) / B.o            # settlements after this bar's open, up to its close
    rank = H.rank[e - 1]
    return j, H.a // tf, nm, S, r.astype(np.float32), f.astype(np.float32), rank.astype(np.int16), B.liq


if __name__ == '__main__':
    t = time.time(); MK[tf] = methods.dow_market(panel, fund, tf)
    nm = one(P['syms'].index('BTCUSDT'))[2]; N = len(P['syms'])
    A = np.lib.format.open_memmap(out + '.npy', 'w+', np.int8, (NB, N, len(nm)))
    R = np.zeros((NB, N), np.float32); F = np.zeros((NB, N), np.float32); K = np.full((NB, N), 32000, np.int16); Lq = np.zeros((NB, N), bool)
    with Pool(procs) as pool:
        for x in pool.imap_unordered(one, range(N), chunksize=2):
            if x is None: continue
            j, a, _, S, r, f, k, q = x; s = slice(a, a + len(r)); A[s, j] = S; R[s, j] = r; F[s, j] = f; K[s, j] = k; Lq[s, j] = q
    A.flush(); open(out + '.txt', 'w').write('\n'.join(nm) + '\n'); np.savez(out + '_px.npz', R=R, F=F, rank=K, liq=Lq)
    print(f'{tf}h: {A.shape}, {time.time() - t:.0f}s')
