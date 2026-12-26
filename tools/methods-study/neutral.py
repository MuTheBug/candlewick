# Coin against coin: long the coins a reading likes most, short the ones it likes least, half the money
# each side, so the market's direction drops out. Same costs, funding and volatility target as Echo's
# book. Prints 2020-04..2023-12 only.
#   python3 neutral.py <echo data dir> <book readings prefix> <panel dir> [min daily volume, millions]
import sys
from multiprocessing import Pool
import numpy as np
from book import Book, stats
from books import load

G = {}


def neutral(B, S, frac=0.2, lo=20):
    """Score +-1/vol for the top and bottom `frac` of the tradable coins by S, the two sides equal in risk."""
    T, N = S.shape; O = np.zeros((T, N))
    for t in range(T):
        i = np.flatnonzero(B.elig[t] & np.isfinite(S[t]) & (B.iv[t] > 0))
        if len(i) < lo: continue
        k = max(3, int(len(i) * frac)); o = i[np.argsort(S[t, i], kind='stable')]
        O[t, o[-k:]] = 1.0 / k; O[t, o[:k]] = -1.0 / k
        L = (O[t, o[-k:]] * B.iv[t, o[-k:]]).sum(); H = (-O[t, o[:k]] * B.iv[t, o[:k]]).sum(); O[t, o[-k:]] /= L; O[t, o[:k]] /= H
    return O


def one(k):
    B, a, names, j = G['x']; S = np.asarray(a[:, j, k], dtype=np.float64)
    if np.abs(S).sum() == 0: return k, None
    return k, [B.run(neutral(B, S, f), top=0, spans=s) for f in (0.1, 0.2, 0.33) for s in ((3.0, 5.0, 8.0), (8.0, 12.0, 20.0))] + [B.run(neutral(B, S, 0.2), top=0, cost=0.0)]


if __name__ == '__main__':
    G['x'] = load(*sys.argv[1:4]); B, a, names, j = G['x']
    if len(sys.argv) > 4: B.__init__(sys.argv[1], min_dvol=float(sys.argv[4]) * 1e6)
    A = B.days('2020-04-03', '2023-12-31'); Y = [B.days(f'{y}-01-01' if y > 2020 else '2020-04-03', f'{y}-12-31') for y in range(2020, 2024)]; sh = lambda x, s=A: stats(x[s])[1]
    ec = B.run(B.trend); print('coins tradable per day, by year: ' + ' '.join(f'{B.elig[k].sum(1).mean():.0f}' for k in Y))
    with Pool(4) as p: R = [r for r in p.imap_unordered(one, range(len(names)), chunksize=3) if r[1] is not None]
    R.sort(key=lambda r: -np.mean([sh(x) for x in r[1][:6]]))
    print('Sharpe with the top/bottom 10%, 20%, 33% of coins (fast, slow smoothing each), without costs, by year (20%, fast), correlation with Echo, half and half with Echo')
    for k, r in R[:16] + R[-8:]:
        print(f'  {names[k]:30s} ' + ' '.join(f'{sh(x):+.2f}' for x in r[:6]) + f'   free {sh(r[6]):+.2f}   ' + ' '.join(f'{sh(r[2], q):+.2f}' for q in Y) + f'   corr {np.corrcoef(r[2][A], ec[A])[0, 1]:+.2f}   half {sh((r[2] + ec) / 2):+.2f} (Echo {sh(ec):+.2f})')
