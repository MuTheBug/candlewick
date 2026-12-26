# Echo with the order-flow book on accounts of real size: Bybit's 5 USDT smallest order, the trader's
# own rules for which changes it trades (echobot/bot/trader.py), coins too coarse for the money left
# out. How many coins a side, and which small positions to drop? Prints 2020-04..2023-12 only, unless
# "final" is given.
#   python3 practical.py <echo data dir> <panel dir> [final]
import sys
from multiprocessing import Pool
import numba as nb
import numpy as np
from book import EXCLUDE, Book, stats
from flow import daily, ema
from flow2 import echo, ranks, raw, run, sides, unit

G = {}


@nb.njit(cache=True)
def replay(T, R, F, has, money, band, min_order, cps):
    """echobot's order rules, the smallest order as a share of an account of `money`."""
    n, m = T.shape; h = np.zeros(m); net = np.zeros(n); turn = np.zeros(n); cnt = np.zeros(n); fl = min_order / money; gr = np.zeros(n); fees = np.zeros(n)
    for d in range(n):
        x = 1.0
        if d > 0:
            p = 0.0; f = 0.0
            for j in range(m): p += h[j] * R[d, j]; f += h[j] * F[d, j]
            x = 1.0 + p - f
            for j in range(m): h[j] = h[j] * (1 + R[d, j]) / (1 + p) if has[d, j] else 0.0
        c = 0.0
        for j in range(m):
            t, w = T[d, j], h[j]; q = t - w
            if t == 0 and w == 0: continue
            if t == 0: go = True
            elif w == 0: go = abs(q) >= fl
            else: go = abs(q) >= max(fl, band * abs(t))
            if go: c += abs(q); h[j] = t
            if h[j] != 0: cnt[d] += 1; gr[d] += abs(h[j])
        net[d] = x * (1 - c * cps) - 1; turn[d] = c
    return net, turn, cnt, gr


def cut(W, k):
    """The k largest positions, rescaled to the gross before the cut."""
    if not k: return W
    O = np.zeros_like(W)
    for t in range(len(W)):
        i = np.argsort(-np.abs(W[t]), kind='stable')[:k]; g, q = np.abs(W[t]).sum(), np.abs(W[t, i]).sum()
        if q > 0: O[t, i] = W[t, i] * g / q
    return O


def drop(T, f):
    """Targets under `f` of the money are not held; the rest is rescaled to the gross before."""
    if not f: return T
    O = np.where(np.abs(T) >= f, T, 0.0); a, b = np.abs(T).sum(1), np.abs(O).sum(1)
    return O * np.where(b > 0, a / np.where(b > 0, b, 1), 0.0)[:, None]


def job(a):
    lab, S, side, frac, w, K, fl, moneys = a; B, E, m = G['x']
    W = E if not S else E + w * unit(B, raw(B, sides(B, m, side, frac), (3, 5, 8), 0)); T = drop(run(B, cut(W, K), cap=1e9)[2], fl)
    return lab, [replay(T, B.R, B.F, B.has, q, 0.10, 5.0, 7e-4) for q in moneys]


if __name__ == '__main__':
    final = 'final' in sys.argv; excl = ('BTC', 'ETH'); EXCLUDE.update(excl); B = Book(sys.argv[1])
    V, TB, _ = daily(sys.argv[2], B); on = V > 0; r = np.where(on, (2 * TB - V) / np.where(on, V, 1), 0.0); mix = sum(ranks(B, ema(r, n, on)) for n in (10, 20, 30)) / 3
    G['x'] = (B, unit(B, echo(B)), mix); P = [B.days('2020-04-03', '2023-12-31')] + ([B.days('2024-01-01', '2026-11-30')] if final else [])
    Y = [B.days(f'{y}-01-01' if y > 2020 else '2020-04-03', f'{y}-12-31') for y in range(2020, 2027 if final else 2024)]
    M = (200.0, 1000.0); name = lambda s: f'{s} a side' if s > 3 else '20% a side'
    print(f'{"without " + "/".join(excl):34s} ' + ' | '.join(f'account of ${m:.0f}' for m in M))
    jobs = [('Echo alone', False, 0, 0, 0, 0, f, M) for f in (0, .025)] + [(f'flow {name(s)}, over {f:.1%}', True, s, 0 if s > 3 else .2, 1.0, 0, f, M) for s in (3, 15, 10, 8, 6, 5) for f in (.005, .01, .02, .025, .03, .04, .05, .075, .10)] + \
           [(f'flow {name(s)}, {K} largest', True, s, 0 if s > 3 else .2, 1.0, K, 0, M) for s in (3, 15, 10, 8, 6, 5) for K in (30, 24, 20, 16, 12)]
    with Pool(4) as p: rr = p.map(job, jobs, chunksize=2)
    for lab, o in rr:
        print(f'{lab:34s} ' + ' | '.join(' -> '.join(f'{stats(x[0][q])[0]:+5.0%} Sharpe {stats(x[0][q])[1]:.2f} worst {stats(x[0][q])[2]:4.0%}' for q in P) for x in o)
              + f' | by year {" ".join(f"{stats(o[0][0][q])[1]:+.1f}" for q in Y)} | coins {o[0][2][P[-1]].mean():3.0f} gross {o[0][3][P[-1]].mean():.2f} turnover {o[0][1][P[-1]].mean():.2f}')
