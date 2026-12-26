# How solid are the additions to Echo? Neighbouring sizes, weights, and other book settings.
# Prints 2020-04..2023-12 only.
#   python3 robust.py <echo data dir> <book readings prefix> <panel dir>
import sys
from multiprocessing import Pool
import numpy as np
from book import Book, stats
from books import load

FAM = [('ichi_cloud', '24h'), ('ichi_score', '24h'), ('ichi_cloud', '4h'), ('ichi_score', '4h'), ('pnf_signal', '4h'), ('pnf_signal', '24h'), ('renko_dir', '24h'), ('renko_trend', '4h'),
       ('smc_trend', '24h'), ('gann_hilo', '24h'), ('amt_poc', '24h'), ('amt_value', '24h'), ('dow_trend', '24h'), ('fork_slope', '24h'), ('vsa_pressure', '24h'), ('range_structure', '4h')]
W = (0.25, 0.5, 1.0, 2.0)
SET = [dict(), dict(top=5), dict(top=12), dict(top=20), dict(spans=(2.0, 3.0, 5.0)), dict(spans=(5.0, 10.0, 15.0)), dict(tv=0.4, gross=1.5), dict(cost=14.0)]
G = {}


def one(k):
    B, a, names, j = G['x']; S = np.asarray(a[:, j, k], dtype=np.float64); m = B.elig[:1461]
    f = S * np.abs(B.trend[:1461][m]).mean() / max(np.abs(S[:1461][m]).mean(), 1e-12)
    g = np.where(np.sign(S) == np.sign(B.trend), 1.0, np.where(S == 0, 0.5, 0.0))
    return k, [B.run(B.trend + w * f) for w in W] + [B.run(B.trend * g)], [B.run(B.trend + 0.5 * f, **s) for s in SET[1:]]


if __name__ == '__main__':
    G['x'] = load(*sys.argv[1:4]); B, a, names, j = G['x']; A = B.days('2020-04-03', '2023-12-31'); sh = lambda x: stats(x[A])[1]
    H = [B.days(*q) for q in (('2020-04-03', '2020-09-30'), ('2020-10-01', '2021-03-31'), ('2021-04-01', '2021-09-30'), ('2021-10-01', '2022-03-31'), ('2022-04-01', '2022-09-30'),
                              ('2022-10-01', '2023-03-31'), ('2023-04-01', '2023-09-30'), ('2023-10-01', '2023-12-31'))]
    base = [B.run(B.trend, **s) for s in SET]; ks = [names.index(f'{r}|{t}|{z}') for r, t in FAM for z in ('small', 'medium', 'large') if f'{r}|{t}|{z}' in names]
    print('Echo with other settings: ' + '  '.join(f'{s or "as is"} {sh(b):+.2f}' for s, b in zip(SET, base)))
    print(f'{"":30s} Sharpe gain at weight ' + ' '.join(f'{w:5.0%}' for w in W) + '  gate | +50% with top5, top12, top20, faster, slower, half risk, double cost | better half-years of 8 at +50% | t of the daily gain')
    with Pool(4) as p: res = p.map(one, ks, chunksize=2)
    for k, w, s in res:
        d = w[1][A] - base[0][A]
        print(f'{names[k]:30s} {"":23s}' + ' '.join(f'{sh(x) - sh(base[0]):+.2f}' for x in w) + '     | ' + ' '.join(f'{sh(x) - sh(b):+.2f}' for x, b in zip(s, base[1:]))
              + f' | {sum(stats(w[1][h])[1] > stats(base[0][h])[1] for h in H)} | {d.mean() / d.std(ddof=1) * len(d) ** .5:+.1f}')
