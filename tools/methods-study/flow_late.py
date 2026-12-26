# The order-flow book and Echo traded hours after the daily close instead of right at it, on hourly
# prices.   python3 flow_late.py <echo data dir> <panel dir>
import sys
import numpy as np
from book import Book, stats
from flow import daily, ema
from flow2 import echo, ranks, raw, run, sides, unit

B = Book(sys.argv[1]); panel = sys.argv[2]; V, TB, K = daily(panel, B); on = V > 0; r = np.where(on, (2 * TB - V) / np.where(on, V, 1), 0.0)
P = (B.days('2020-04-03', '2023-12-31'), B.days('2024-01-01', '2026-11-29')); mix = sum(ranks(B, ema(r, n, on)) for n in (10, 20, 30)) / 3
two = lambda x: '  ->  '.join(f'{stats(x[q])[0]:+5.0%}/yr Sharpe {stats(x[q])[1]:+.2f} worst {stats(x[q])[2]:4.0%}' for q in P)
Wf = raw(B, sides(B, mix, 3, .2), (3, 5, 8), 0); We = echo(B); R0 = B.R.copy()
syms = [s[:-4] for s in open(f'{panel}/symbols.txt').read().split()]; j = np.array([syms.index(c) for c in B.cols]); C = np.load(f'{panel}/c.npy', mmap_mode='r'); T = len(B.R)
px = lambda h: np.asarray(C[np.minimum(np.arange(T) * 24 + 23 + h, len(C) - 1)], dtype=np.float64)[:, j]      # price h hours after each day's close
c0 = px(0); print('largest gap between the daily file\'s close and the hourly panel: %.4f%%' % (100 * np.nanpercentile(np.abs(c0 / B.close.to_numpy() - 1), 99.9)))
for h in (0, 1, 2, 4, 8, 12):
    p = px(h); q = np.vstack([np.full((1, p.shape[1]), np.nan), p[1:] / p[:-1] - 1]); B.R = np.where(np.isfinite(q), q, 0.0)
    print(f'traded {h:2d} h after the close:  flow {two(run(B, Wf)[0])}   |  Echo {two(run(B, unit(B, We), cap=1e9)[0])}   |  both {two(run(B, unit(B, We) + unit(B, Wf), cap=1e9)[0])}')
