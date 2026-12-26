# The order-flow book taken apart: market buys minus market sells as a share of volume, averaged over
# n days, coin against coin. Prints 2020-04..2023-12 only.
#   python3 flow.py <echo data dir> <panel dir>
import sys
from multiprocessing import Pool
import numpy as np
import pandas as pd
from book import Book, stats

G = {}


def daily(panel, B):
    """Daily volume, taker-buy volume and trade count of the book's coins, from the hourly panel."""
    syms = [s[:-4] for s in open(f'{panel}/symbols.txt').read().split()]; j = np.array([syms.index(c) for c in B.cols]); out = []
    for k in ('qv', 'tbq', 'trades'):
        x = np.load(f'{panel}/{k}.npy', mmap_mode='r'); T = x.shape[0] // 24; y = np.zeros((T, len(j)))
        for t in range(0, T, 200):
            e = min(T, t + 200); y[t:e] = np.nan_to_num(np.asarray(x[t * 24:e * 24], dtype=np.float64)).reshape(e - t, 24, -1).sum(1)[:, j]
        out.append(y)
    return out


def ema(x, n, on):
    """EMA over the days a coin traded, seeded with the first n values' average like the app's."""
    d = pd.DataFrame(np.where(on, x, np.nan)); return d.ewm(span=n, min_periods=max(5, n // 2)).mean().to_numpy()


def legs(B, S, frac, lo=20, side=0, kmin=3):
    T, N = S.shape; O = np.zeros((T, N))
    for t in range(T):
        i = np.flatnonzero(B.elig[t] & np.isfinite(S[t]) & (B.iv[t] > 0))
        if len(i) < lo: continue
        k = max(kmin, int(len(i) * frac)); o = i[np.argsort(S[t, i], kind='stable')]; u, d = o[-k:], o[:k]
        if side >= 0: O[t, u] = 1 / B.iv[t, u].sum()
        if side <= 0: O[t, d] = -1 / B.iv[t, d].sum()
    return O


def job(a):
    B, S = G['B'], G['S'][a[0]]; f, sp, side, cost = a[1:5]
    return B.run(legs(B, S, f, side=side), top=0, spans=sp, cost=cost)


if __name__ == '__main__':
    B = Book(sys.argv[1]); V, TB, K = daily(sys.argv[2], B); on = V > 0; D = 2 * TB - V; r = np.where(on, D / np.where(on, V, 1), 0.0)
    A = B.days('2020-04-03', '2023-12-31'); Y = [B.days(f'{y}-01-01' if y > 2020 else '2020-04-03', f'{y}-12-31') for y in range(2020, 2024)]; sh = lambda x, s=A: stats(x[s])[1]
    NS = (3, 5, 10, 20, 30, 50, 80, 120); S = {}
    for n in NS:
        S[f'share {n}d'] = ema(r, n, on); S[f'volume-weighted {n}d'] = ema(D, n, on) / ema(V, n, on)
        S[f'against own past {n}d'] = ema(r, n, on) - ema(r, 6 * n, on)
    rs = pd.DataFrame(np.where(on, r, np.nan)); S['long-run level (1 year)'] = rs.expanding(60).mean().to_numpy()
    clv = B.close.to_numpy(); S['money flow from candles 20d'] = np.nan * r; G.update(B=B, S=S)
    fast = (3.0, 5.0, 8.0); jobs = [(k, 0.2, fast, 0, 7.0) for k in S if 'candles' not in k]; main = 'share 20d'
    extra = [(main, f, s, 0, 7.0) for f in (0.05, 0.1, 0.2, 0.33, 0.5) for s in ((1.0,), fast, (8.0, 12.0, 20.0))] + [(main, 0.2, fast, 1, 7.0), (main, 0.2, fast, -1, 7.0), (main, 0.2, fast, 0, 0.0), (main, 0.2, fast, 0, 14.0), (main, 0.2, fast, 0, 21.0)]
    with Pool(4) as p: R = p.map(job, jobs + extra, chunksize=2)
    ec = B.run(B.trend); f = lambda x: f'{sh(x):+.2f}   by year ' + ' '.join(f'{sh(x, q):+.2f}' for q in Y) + f'   corr {np.corrcoef(x[A], ec[A])[0, 1]:+.2f}  half with Echo {sh((x + ec) / 2):+.2f}'
    print(f'Echo {f(ec)}')
    for a, x in zip(jobs + extra, R): print(f'{a[0]:28s} share {a[1]:.2f} smooth {"/".join(str(int(q)) for q in a[2]):8s} {("both", "long only", "short only")[a[3]]:10s} cost {a[4]:.0f}   {f(x)}')
