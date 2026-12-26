# One row per signal of 45 triggers (the twelve methods' setups and two plain breakouts), with its
# profit under four exits and what every method said at that moment on this timeframe and the higher
# ones. For filters, votes and models.
#   python3 mixdata.py <panel dir> <funding dir> <hours per bar> <out dir> [max volume rank] [processes]
# Writes mix<tf>.npz: trig, coin, hour (signal bar's close, hours since 2020), side, rank, R (4 exits), C (their
# controls), X (hour each exit is done by, entry price, distance to the stop), F (features; signed ones are
# multiplied by the trade's side, so + means "agrees"), and names.
import os, sys, time, zlib
from multiprocessing import Pool
import numpy as np
import bars, methods
from core import atr, breakout, ema, outcomes, prev, rmax, rmin

panel, fund = sys.argv[1:3]
tf = int(sys.argv[3]); out = sys.argv[4]
maxrank = int(sys.argv[5]) if len(sys.argv) > 5 else 1000
procs = int(sys.argv[6]) if len(sys.argv) > 6 else 4
P = bars.open_panel(panel)
HTF = {1: (4, 24), 4: (24,), 24: ()}[tf]
SPAN = {1: 720, 4: 180, 24: 30}[tf]
T = [('Point & figure', 'double top', 0), ('Point & figure', 'triple top', 0), ('Point & figure', 'double top', 1), ('Point & figure', 'pullback', 0),
     ('Order flow', 'breakout with buyers', 1), ('Order flow', 'cvd divergence', 2), ('Order flow', 'absorption', 1), ('Order flow', 'flow trend', 1),
     ('Ichimoku', 'tk cross', 1), ('Ichimoku', 'three signals', 1), ('Ichimoku', 'cloud breakout', 1), ('Ichimoku', 'kijun bounce', 1),
     ('Gann', 'hilo activator', 2), ('Gann', 'swing chart', 2), ('Gann', 'square of nine', 1), ('Gann', '50% retracement', 1),
     ('Dow', 'break', 1), ('Dow', 'break', 2), ('Dow', 'higher low', 1),
     ('SMC/ICT', 'bos', 1), ('SMC/ICT', 'choch', 1), ('SMC/ICT', 'order block', 1), ('SMC/ICT', 'fair value gap', 1), ('SMC/ICT', 'sweep', 1),
     ('SMC/ICT', 'prior low sweep', 1), ('SMC/ICT', 'ict 2022', 1), ('SMC/ICT', 'ote', 1),
     ('VSA', 'effort and result', 1), ('VSA', 'spring', 1), ('VSA', 'no supply', 1), ('VSA', 'stopping volume', 1),
     ('Market profile', 'balance breakout', 0), ('Market profile', 'acceptance', 0), ('Market profile', '80% rule', 0), ('Market profile', 'failed auction', 0),
     ('Market profile', 'value migration', 0), ('Renko', 'brick breakout', 1), ('Renko', 'range bar structure', 1), ('Renko', 'brick pullback', 1),
     ('Pitchfork', 'hagopian (Schiff)', 2), ('Pitchfork', 'median break', 1), ('Harmonics', 'any, D confirmed', 1), ('Wolfe', 'strict', 1),
     ('Breakout', '20 bars', 0), ('Breakout', '55 bars', 0)]
MK = {}
UNSIGNED = ('rel_volume', 'atr_pct', 'atr_ratio', 'range20', 'log_rank')


def features(H, t):
    """Signed readings per bar of a timeframe (+ bullish, - bearish) and unsigned ones."""
    B = bars.Bars(H, t); X = methods.Ctx(B, H, {z: MK[t][z][B.hour // t] for z in range(3)})
    S, st = methods.signals(X, 1)
    st = dict(st)
    st['ema200_side'] = X.side200.astype(float)
    st['ema200_dist'] = np.clip(np.where(np.isfinite(X.e200) & (X.at > 0), (B.c - X.e200) / np.where(X.at > 0, X.at, 1), 0.0), -10, 10)
    st['delta_z'] = np.nan_to_num(np.clip(X.z, -4, 4))
    fr = np.diff(np.concatenate([[0.0], H.fcum]))[:H.n]       # funding paid lately, in % of price a day
    cs = np.concatenate([[0.0], np.cumsum(fr)]); e = (np.arange(B.n) + 1) * t
    st['funding_3d'] = np.clip((cs[e] - cs[np.maximum(0, e - 72)]) / B.c / 3 * 100, -1, 1)
    r = B.c / np.concatenate([np.full(min(20, B.n), np.nan), B.c[:-20]])[:B.n]
    st['momentum20'] = np.nan_to_num(np.clip(np.log(r) / (X.at / B.c * np.sqrt(20)), -5, 5))
    un = {'rel_volume': np.nan_to_num(np.clip(B.v / np.where(X.vavg > 0, X.vavg, np.nan), 0, 10)),
          'atr_pct': np.nan_to_num(X.at / B.c * 100), 'atr_ratio': np.nan_to_num(X.at / B.c / np.where(X.box > 0, X.box, np.nan)),
          'range20': np.nan_to_num(np.clip((X.hh20 - X.ll20) / X.at, 0, 40))}
    return B, X, S, st, un


def one(j):
    H = bars.Hours(panel, fund, j)
    if H.n == 0 or not ((H.roll >= bars.MIN_30D) & (H.rank <= maxrank)).any():
        return None
    B, X, S1, st, un = features(H, tf)
    rank = H.rank[(np.arange(B.n) + 1) * tf - 1]
    ok = B.liq & (rank <= maxrank)
    names = [f'{k}' for k in st]; col = [st[k] for k in st]
    close = B.hour + tf
    for t in HTF:
        b, _, _, s2, _ = features(H, t)
        k = np.searchsorted(b.hour + t, close, side='right') - 1        # the last higher bar already closed
        for q in s2:
            names.append(f'{q}@{t}h'); col.append(np.where(k >= 0, s2[q][np.maximum(k, 0)], 0.0))
    un['log_rank'] = np.log(rank.astype(float))
    F = np.nan_to_num(np.array(col, dtype=np.float32)); U = np.array([un[k] for k in UNSIGNED], dtype=np.float32)
    lists = {1: {(m, s): (L, x) for m, s, L, x in S1}}
    for z in (0, 2):
        need = {m for m, _, q in T if q == z and m != 'Breakout'}
        lists[z] = {(m, s): (L, x) for m, s, L, x in methods.signals(X, z, only=need)[0]}
    rows = []
    for ti, (m, s, z) in enumerate(T):
        if m == 'Breakout':
            nb = int(s.split()[0]); sg = breakout(B.c, prev(rmax(B.h, nb)), prev(rmin(B.l, nb)))
            i = np.flatnonzero(sg); d = sg[i].astype(np.int64); e = np.zeros(len(i))
            L = [i, d, B.c[i] - d * 2 * X.at[i], np.full(len(i), np.nan), e, e.astype(np.int64)]
            half = nb // 2; dn, up = prev(rmin(B.l, half)), prev(rmax(B.h, half))
            x = np.where(B.c < dn, -1.0, np.where(B.c > up, 1.0, 0.0))
        else:
            L, x = lists[z][(m, s)]
        keep = ok[L[0]]; L = [q[keep] for q in L]
        if len(L[0]) == 0:
            continue
        R = np.zeros((len(L[0]), 4, 2)); E = np.zeros((len(L[0]), 6))
        outcomes(B.o, B.h, B.l, B.c, X.at, B.FA, B.FM, ok, *L, x, 1.0, SPAN, zlib.crc32(f'{B.sym}{ti}'.encode()), R, E)
        g = np.isfinite(R[:, :, 0]).any(1); i, d = L[0][g], L[1][g]
        rows.append((np.full(len(i), ti, np.int8), np.full(len(i), j, np.int16), close[i].astype(np.int32), d.astype(np.int8),
                     rank[i].astype(np.int16), R[g, :, 0].astype(np.float32), R[g, :, 1].astype(np.float32),
                     np.hstack([close[np.clip(E[g, :4], 0, B.n - 1).astype(int)], E[g, 4:]]).astype(np.float64),
                     np.concatenate([F[:, i] * d, U[:, i]]).T.astype(np.float16)))
    if not rows:
        return None
    return names + list(UNSIGNED), [np.concatenate(z) for z in zip(*rows)]


if __name__ == '__main__':
    os.makedirs(out, exist_ok=True); t = time.time()
    for q in (tf,) + HTF:
        MK[q] = methods.dow_market(panel, fund, q)
    one(P['syms'].index('BTCUSDT'))
    js = sorted(range(len(P['syms'])), key=lambda j: zlib.crc32(str(j).encode()))
    with Pool(procs) as pool:
        got = [r for r in pool.imap_unordered(one, js, chunksize=2) if r is not None]
    names = got[0][0]
    cols = [np.concatenate(z) for z in zip(*(g[1] for g in got))]
    k = np.lexsort((cols[0], cols[1], cols[2]))
    np.savez(f'{out}/mix{tf}.npz', **{q: c[k] for q, c in zip(('trig', 'coin', 'hour', 'side', 'rank', 'R', 'C', 'X', 'F'), cols)},
             names=np.array(names), trigs=np.array([f'{m}: {s} ({methods.SIZES[z]})' if m != 'Breakout' else f'{m}: {s}' for m, s, z in T]))
    print(f'{tf}h: {len(cols[0])} signals, {len(names)} features, {time.time() - t:.0f}s')
