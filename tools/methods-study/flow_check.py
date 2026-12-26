# Trying to break the order-flow book: shuffled readings, profit by source, by side, by coin size,
# without its best days and coins, and with late or costlier execution. Both periods.
#   python3 flow_check.py <echo data dir> <panel dir>
import sys
from multiprocessing import Pool
import numpy as np
from book import Book, _simulate, stats
from flow import daily, ema
from flow2 import echo, ranks, raw, run, sides, unit

G = {}
SM = (3, 5, 8)


def shuffled(seed):
    """The same book on readings dealt to random coins: each coin gets another coin's whole history, so the
    turnover stays the same and only the link between a coin and its own flow is cut."""
    B, mix, P = G['x']; g = np.random.default_rng(seed); X = np.full(mix.shape, np.nan)
    p = g.permutation(mix.shape[1]); src = G['e'][:, :, p]
    S = sum(ranks(B, np.where(np.isfinite(src[k]), src[k], np.nan)) for k in range(3)) / 3
    x = run(B, raw(B, sides(B, S, 3, .2), SM, 0))[0]; return [stats(x[q])[1] for q in P]


if __name__ == '__main__':
    B = Book(sys.argv[1]); V, TB, K = daily(sys.argv[2], B); on = V > 0; r = np.where(on, (2 * TB - V) / np.where(on, V, 1), 0.0)
    P = (B.days('2020-04-03', '2023-12-31'), B.days('2024-01-01', '2026-11-30')); e = np.array([ema(r, n, on) for n in (10, 20, 30)]); mix = sum(ranks(B, x) for x in e) / 3
    two = lambda x: '  ->  '.join(f'{stats(x[q])[0]:+5.0%}/yr Sharpe {stats(x[q])[1]:+.2f} worst {stats(x[q])[2]:4.0%}' for q in P)
    W = raw(B, sides(B, mix, 3, .2), SM, 0); x, tn, T = run(B, W); print(f'{"the book":58s} {two(x)}'); print(f'{"coins tradable a day":58s} {B.elig[P[0]].sum(1).mean():.0f}  ->  {B.elig[P[1]].sum(1).mean():.0f};  last month {B.elig[-30:].sum(1).mean():.0f}')
    # where the profit comes from
    H = np.vstack([np.zeros((1, T.shape[1])), T[:-1]]); pr, fu = H * B.R, -H * B.F
    for q, lab in zip(P, ('2020-23', '2024-26')):
        L = np.where(H > 0, 1, 0); y = q.sum() / 365
        print(f'  {lab}: a year, in units of the account: price {pr[q].sum() / y:+.2f} (longs {(pr * L)[q].sum() / y:+.2f}, shorts {(pr * (1 - L))[q].sum() / y:+.2f}), funding {fu[q].sum() / y:+.2f}, costs {-(tn[q] * 7e-4).sum() / y:+.2f}')
    mk = np.where(B.elig, B.R, np.nan)
    with np.errstate(all='ignore'): m = np.nan_to_num(np.nanmean(mk, 1))
    b = [np.cov(x[q], m[q])[0, 1] / m[q].var() for q in P]; print(f'  exposure to the average coin (beta): {b[0]:+.2f} -> {b[1]:+.2f}')
    c = (pr + fu); 
    for q, lab in zip(P, ('2020-23', '2024-26')):
        tot = c[q].sum(0); o = np.argsort(-tot); d = x[q]; k = np.argsort(-d); s = d.copy(); s[k[:10]] = 0
        y = x.copy(); y[q] = x[q] - c[q][:, o[:10]].sum(1); z = x.copy(); z[q] = s
        print(f'  {lab}: {np.mean(tot[tot != 0] > 0):.0%} of {np.sum(tot != 0)} coins made money; without the 10 best coins Sharpe {stats(y[q])[1]:+.2f}, without the 10 best days {stats(z[q])[1]:+.2f}; best coins ' + ', '.join(f'{B.cols[i]} {tot[i]:+.2f}' for i in o[:5]))
    hy = [(f'{y}-{a}', f'{y}-{b}') for y in range(2020, 2027) for a, b in (('01-01', '06-30'), ('07-01', '12-31'))]
    print('  Sharpe by half-year: ' + ' '.join(f'{a[:4]}{"a" if a.endswith("01-01") else "b"} {stats(x[B.days(a, z)])[1]:+.1f}' for a, z in hy if B.days(a, z).sum() > 40 and x[B.days(a, z)].std() > 0))
    for lab, kw in (('only coins above 100M a day', dict(min_dvol=100e6)), ('only coins above 50M a day', dict(min_dvol=50e6)), ('all above 10M a day', dict(min_dvol=10e6))):
        b2 = Book(sys.argv[1], **kw); m2 = sum(ranks(b2, z) for z in e) / 3; print(f'{lab:58s} {two(run(b2, raw(b2, sides(b2, m2, 3, .2), SM, 0))[0])}')
    for c_ in (14, 21, 30): print(f'{f"costs {c_ / 100:.2f}% a side instead of 0.07%":58s} {two(run(B, W, cost=c_)[0])}')
    for q, lab in ((np.where(np.isfinite(mix), mix * 0 + np.nan_to_num(ema(B.F, 20, on)), np.nan), 'control: sorted by funding instead'), (np.where(np.isfinite(mix), -np.nan_to_num(ema(B.F, 20, on)), np.nan), 'control: sorted by minus funding'),
                   (np.where(np.isfinite(mix), np.nan_to_num(B.trend), np.nan), "control: sorted by Echo's strength"), (np.where(np.isfinite(mix), np.log(np.maximum(ema(V, 20, on), 1)), np.nan), 'control: sorted by volume'),
                   (np.where(np.isfinite(mix), -np.nan_to_num(B.vol), np.nan), 'control: sorted by low volatility')):
        print(f'{lab:58s} {two(run(B, raw(B, sides(B, q, 3, .2), SM, 0))[0])}')
    G.update(x=(B, mix, P), e=e)
    with Pool(4) as p: s = np.array(p.map(shuffled, range(60), chunksize=3))
    real = [stats(x[q])[1] for q in P]
    for k in range(2): print(f'60 shuffles, {("2020-23", "2024-26")[k]}: average Sharpe {s[:, k].mean():+.2f}, best {s[:, k].max():+.2f}; the real one {real[k]:+.2f} is {(real[k] - s[:, k].mean()) / s[:, k].std(ddof=1):.1f} standard deviations above')
