# Each method as a daily book like Echo's, and added to Echo. Prints 2020-04..2023-12 only.
#   python3 books.py <echo data dir> <book readings prefix> <panel dir> methods|readings
# alone: the method's reading replaces Echo's trend strength. +50% / +100%: added to it (scaled to the
# same size). gate: Echo's position is halved when the method is neutral and dropped when it
# disagrees. blend: half the money in each book.
import sys
from multiprocessing import Pool
import numpy as np
from book import Book, stats

GROUP = {'SMC/ICT': ('smc_',), 'Market profile': ('amt_',), 'Dow': ('dow_trend',), 'Harmonics': ('harmonic',), 'Gann': ('gann_',),
         'VSA': ('vsa_',), 'Ichimoku': ('ichi_',), 'Point & figure': ('pnf_',), 'Pitchfork': ('fork_',), 'Wolfe': ('wolfe',),
         'Renko': ('renko_', 'range_'), 'Order flow': ('flow_', 'delta_z')}


def load(data, prefix, panel):
    B = Book(data); a = np.load(prefix + '.npy', mmap_mode='r'); names = open(prefix + '.txt').read().split('\n')[:-1]
    syms = [s[:-4] for s in open(f'{panel}/symbols.txt').read().split()]
    j = np.array([syms.index(c) for c in B.cols])
    return B, a, names, j


def group_score(a, names, j, method):
    """A method's reading: the average of its states over timeframes and sizes, each scaled to a typical size of 1."""
    out = 0.0; n = 0
    for k, nm in enumerate(names):
        if any(nm.startswith(p) for p in GROUP[method]):
            x = np.asarray(a[:, j, k], dtype=np.float64); s = np.abs(x[:1461]).mean()
            if s > 0: out = out + x / s; n += 1
    return out / n


def variants(B, S):
    m = B.elig[:1461]; k = np.abs(B.trend[:1461][m]).mean() / max(np.abs(S[:1461][m]).mean(), 1e-12); f = S * k
    g = np.where(np.sign(S) == np.sign(B.trend), 1.0, np.where(S == 0, 0.5, 0.0))
    al = B.run(f); ec = B.run(B.trend)
    return {'alone': al, '+50%': B.run(B.trend + 0.5 * f), '+100%': B.run(B.trend + f), 'gate': B.run(B.trend * g), 'blend': (al + ec) / 2}


def _one(k):
    x = np.asarray(G['a'][:, G['j'], k], dtype=np.float64)
    return k, {n: v for n, v in variants(G['B'], x).items()}


G = {}
if __name__ == '__main__':
    B, a, names, j = load(*sys.argv[1:4]); G.update(a=a, j=j, B=B)
    A = B.days('2020-04-03', '2023-12-31'); Y = [B.days(f'{y}-01-01' if y > 2020 else '2020-04-03', f'{y}-12-31') for y in range(2020, 2024)]
    ec = B.run(B.trend); sh = lambda x, k: stats(x[k])[1]
    e = stats(ec[A]); print(f'Echo 2020-23: {e[0]:.0%} a year, Sharpe {e[1]:.2f}, worst fall {e[2]:.0%}; by year ' + ' '.join(f'{sh(ec, k):.2f}' for k in Y))
    if sys.argv[4] == 'methods':
        tot = 0.0
        for m in list(GROUP) + ['ALL TWELVE']:
            if m == 'ALL TWELVE': S = tot
            else: S = group_score(a, names, j, m); tot = tot + S / np.abs(S[:1461][B.elig[:1461]]).mean()
            v = variants(B, S); c = np.corrcoef(v['alone'][A], ec[A])[0, 1]
            print(f'{m:15s} corr {c:+.2f}  ' + '  '.join(f'{n} {sh(x, A):+.2f} ({stats(x[A])[0]:+.0%})' for n, x in v.items())
                  + '   by year +50%: ' + ' '.join(f'{sh(v["+50%"], k) - sh(ec, k):+.2f}' for k in Y))
    else:
        with Pool(4) as p: r = p.map(_one, range(len(names)), chunksize=4)
        rows = []
        for k, v in r:
            d = {n: sh(x, A) for n, x in v.items()}
            rows.append((d['+50%'], names[k], d, np.corrcoef(v['alone'][A], ec[A])[0, 1], [sh(v['+50%'], q) - sh(ec, q) for q in Y]))
        rows.sort(key=lambda x: -x[0])
        print(f'{np.mean([r[0] > e[1] for r in rows]):.0%} of {len(rows)} readings raise the Sharpe when added at +50%')
        for s, n, d, c, y in rows[:30] + rows[-8:]:
            print(f'{n:32s} corr {c:+.2f}  ' + '  '.join(f'{q} {x:+.2f}' for q, x in d.items()) + '   by year +50%: ' + ' '.join(f'{x:+.2f}' for x in y))
