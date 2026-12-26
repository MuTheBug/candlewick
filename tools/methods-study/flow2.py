# The order-flow book made practical: a fixed number of coins a side, late data, and one account with
# Echo at the same risk. Prints 2020-04..2023-12 only.
#   python3 flow2.py <echo data dir> <panel dir>
import sys
from multiprocessing import Pool
import numpy as np
from book import Book, _simulate, _target, _weights, stats
from flow import daily, ema

G = {}


def ranks(B, S, lo=20):
    """Each day's rank of a reading among the tradable coins, -1 .. +1."""
    O = np.full(S.shape, np.nan)
    for t in range(len(S)):
        i = np.flatnonzero(B.elig[t] & np.isfinite(S[t]) & (B.iv[t] > 0))
        if len(i) >= lo: O[t, i[np.argsort(S[t, i], kind='stable')]] = np.linspace(-1, 1, len(i))
    return O


def sides(B, S, k, frac=0.0):
    """Long the k highest, short the k lowest, equal risk per coin and per side; gross 1."""
    O = np.zeros(S.shape)
    for t in range(len(S)):
        i = np.flatnonzero(np.isfinite(S[t]))
        if len(i) < 20: continue
        n = max(1, min(max(k, int(frac * len(i))), len(i) // 2)); o = i[np.argsort(S[t, i], kind='stable')]
        for q, s in ((o[-n:], 0.5), (o[:n], -0.5)): O[t, q] = s * B.iv[t, q] / B.iv[t, q].sum()
    return O


def raw(B, X, spans, top):                      # smoothed gross-1 weights before the volatility target
    return _weights(X, np.array(spans, dtype=np.float64), top)


def unit(B, W, lb=60):
    """Scale a book to a steady volatility of 1 a year on its own last lb days, one day late."""
    net, _ = _simulate(W, B.R, B.F, 7e-4); s = np.array([net[max(0, t - lb + 1):t + 1].std(ddof=1) * 365 ** .5 if t >= 20 else np.nan for t in range(len(net))])
    k = np.concatenate([[np.nan], 1 / np.where(s[:-1] > 0, s[:-1], np.nan)]); return W * np.nan_to_num(np.minimum(k, 20.0))[:, None]


def run(B, W, tv=0.8, cap=6.0, gross=3.0, cost=7.0):
    net, _ = _simulate(W, B.R, B.F, cost / 1e4); T = np.where(B.has, _target(W, net, tv, 30, cap, gross), 0.0)
    r, tn = _simulate(T, B.R, B.F, cost / 1e4); return r, tn, T


def echo(B): return raw(B, np.where(B.elig, B.trend * B.iv, 0.0), (3, 5, 8), 8)


if __name__ == '__main__':
    B = Book(sys.argv[1]); V, TB, K = daily(sys.argv[2], B); on = V > 0; r = np.where(on, (2 * TB - V) / np.where(on, V, 1), 0.0)
    A = B.days('2020-04-03', '2023-12-31'); Y = [B.days(f'{y}-01-01' if y > 2020 else '2020-04-03', f'{y}-12-31') for y in range(2020, 2024)]; sh = lambda x, s=A: stats(x[s])[1]
    f = lambda x: (lambda s: f'{s[0]:+6.0%} a year  Sharpe {s[1]:+.2f}  worst {s[2]:4.0%}')(stats(x[A])) + '  by year ' + ' '.join(f'{sh(x, q):+.2f}' for q in Y)
    lagged = lambda S, d: np.vstack([np.full((d, S.shape[1]), np.nan), S[:-d]]) if d else S
    E = echo(B); ec = run(B, E)[0]; print(f'{"Echo":52s} {f(ec)}')
    e = {n: ranks(B, ema(r, n, on)) for n in (5, 10, 20, 30, 40)}; mix = (e[10] + e[20] + e[30]) / 3; allmix = sum(e.values()) / 5
    sm = (3, 5, 8); out = {}
    for lab, S, k, fr, sp in [('flow 20d, 20% a side', e[20], 3, .2, sm), ('flow 10/20/30d averaged, 20% a side', mix, 3, .2, sm), ('flow 5..40d averaged, 20% a side', allmix, 3, .2, sm)] + \
            [(f'flow 10/20/30d, {k} coins a side', mix, k, 0, sm) for k in (3, 5, 8, 10, 12, 15, 20)] + [('flow 10/20/30d, 10 a side, slow', mix, 10, 0, (8, 12, 20))]:
        W = raw(B, sides(B, S, k, fr), sp, 0); x, tn, T = run(B, W); out[lab] = (W, x)
        print(f'{lab:52s} {f(x)}  corr {np.corrcoef(x[A], ec[A])[0, 1]:+.2f}  turnover a day {tn[A].mean():.2f}  gross {np.abs(T[A]).sum(1).mean():.2f}  coins {(np.abs(T[A]) > 1e-3).sum(1).mean():.0f}')
    for d in (1, 2, 5):
        x = run(B, raw(B, sides(B, lagged(mix, d), 10), sm, 0))[0]; print(f'{f"flow 10/20/30d, 10 a side, data {d} day(s) late":52s} {f(x)}')
    print('\none account, Echo and the flow book at equal risk:')
    for lab in ('flow 20d, 20% a side', 'flow 10/20/30d averaged, 20% a side', 'flow 10/20/30d, 5 coins a side', 'flow 10/20/30d, 8 coins a side', 'flow 10/20/30d, 10 coins a side', 'flow 10/20/30d, 15 coins a side'):
        for w in (0.5, 1.0):
            W = unit(B, E) + w * unit(B, out[lab][0]); x, tn, T = run(B, W, cap=1e9)
            print(f'  Echo + {w:.0%} x {lab:42s} {f(x)}  turnover {tn[A].mean():.2f}  gross {np.abs(T[A]).sum(1).mean():.2f}  coins {(np.abs(T[A]) > 1e-3).sum(1).mean():.0f}')
    for g in (3.0, 5.0):
        W = unit(B, E); x, _, T = run(B, W, cap=1e9, gross=g); print(f'  Echo alone through the same steps, gross {g:.0f}: {f(x)}')
        W = unit(B, E) + unit(B, out['flow 10/20/30d, 10 coins a side'][0]); x, _, T = run(B, W, cap=1e9, gross=g); print(f'  both, gross {g:.0f}: {f(x)}  gross used {np.abs(T[A]).sum(1).mean():.2f}')
