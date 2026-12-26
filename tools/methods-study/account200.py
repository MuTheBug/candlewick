# A 200 USDT account, day by day: Echo alone against Echo with the order-flow book, compounding or
# locking profit away, with the trader's own order rules (5 USDT smallest order, 10% band, 7 bps a
# side, real funding). Same measurements as echobot/research/studies/usd200.py and lock_*.py.
#   python3 account200.py <echo data dir> <panel dir>
import sys
import numba as nb
import numpy as np
import pandas as pd
import live
from book import EXCLUDE, Book, _simulate, _target, stats
from flow import daily
from flow2 import echo


@nb.njit(cache=True)
def account(T, R, F, has, d0, days, keep, cps, money, band, min_order):
    """The account's total and the part set aside, each day. keep: share of new profit left trading."""
    m = T.shape[1]; E = money; banked = 0.0; h = np.zeros(m); hw = money; tot = np.empty(days); bk = np.empty(days); n = 0
    for k in range(days):
        d = d0 + k
        if k > 0:
            p = 0.0; f = 0.0
            for j in range(m): p += h[j] * R[d, j]; f += h[j] * F[d, j]
            E *= 1.0 + p - f
            if E <= 1.0: tot[k:] = banked; bk[k:] = banked; return tot, bk, n
            for j in range(m): h[j] = h[j] * (1 + R[d, j]) / (1 + p) if has[d, j] else 0.0
            if keep < 1.0 and E > hw:
                take = (E - hw) * (1 - keep); hw = E - take; h *= E / (E - take); E -= take; banked += take; n += 1
        fl = min_order / E; c = 0.0
        for j in range(m):
            t, w = T[d, j], h[j]; q = t - w
            if t == 0 and w == 0: continue
            if (t == 0) or (w == 0 and abs(q) >= fl) or (w != 0 and abs(q) >= max(fl, band * abs(t))): c += abs(q); h[j] = t
        E *= 1 - c * cps; tot[k] = E + banked; bk[k] = banked
    return tot, bk, n


if __name__ == '__main__':
    EXCLUDE.update(('BTC', 'ETH')); B = Book(sys.argv[1]); V, TB, _ = daily(sys.argv[2], B); on = V > 0; r = np.where(on, (2 * TB - V) / np.where(on, V, 1), 0.0)
    W = echo(B); books = {'Echo alone': np.where(B.has, _target(W, _simulate(W, B.R, np.zeros_like(B.F), 7e-4)[0], .8, 30, 6.0, 3.0), 0.0),
                          'Echo + order flow': live.weights(B, r, on, 0), 'Echo + order flow, volumes a day late': live.weights(B, r, on, 1)}
    at = lambda s: int(np.searchsorted(B.index, pd.Timestamp(s, tz='UTC'))); N = len(B.R); go = lambda T, d0, n, keep=1.0, c=7e-4: account(T, B.R, B.F, B.has, d0, n, keep, c, 200.0, 0.10, 5.0)
    for lab, T in books.items():
        ch = lambda x: np.diff(np.concatenate([[200.0], x])) / np.concatenate([[200.0], x[:-1]])
        a = at('2020-04-03'); x = go(T, a, N - a)[0]; s = stats(ch(x)); e = at('2024-01-01'); z = go(T, e, N - e)[0]; q = stats(ch(z)); w = ch(x)
        print(f'{lab}\n  April 2020 - November 2026: {s[0]:+.0%} a year, Sharpe {s[1]:.2f}, worst fall {s[2]:.0%}, worst day {w.min():.0%} ({B.index[a + w.argmin()].date()});  2024-26: {q[0]:+.0%} a year, Sharpe {q[1]:.2f}, worst fall {q[2]:.0%}, worst day {ch(z).min():.0%}')
        i = at('2022-01-01'); lr = np.log1p(ch(go(T, i, N - i)[0])); cs = np.concatenate([[0], np.cumsum(lr)]); win = lambda n: np.exp(cs[n:] - cs[:-n]) - 1
        d, m1, y1 = win(1), win(30), win(365)
        print(f'  200 USDT from any day since 2022: {(200 * m1 / 30).mean():.2f} USDT a day in the first month; 2 USDT or more on {np.mean(d >= .01):.0%} of days, a loss of 2 or more on {np.mean(d <= -.01):.0%}; within a month {np.mean(m1 >= .01):.0%}; worst day {200 * d.min():.0f}, worst month {200 * m1.min():.0f}; '
              f'after a year {np.median(200 * (1 + y1)):.0f} (median), {np.percentile(200 * (1 + y1), 10):.0f} (one in ten), below 200 {np.mean(y1 < 0):.0%}')
        for start in ('2022-01-01', '2024-01-01'):
            i = at(start)
            for keep, l in ((1.0, 'all of it kept trading'), (.5, 'half of new profit locked'), (0.0, 'all new profit locked')):
                t, b, n = go(T, i, N - i, keep); dd = (t / np.maximum.accumulate(t) - 1).min()
                print(f'  from {start}, {l:26s}: {t[-1]:9.0f} at the end ({b[-1]:7.0f} set aside, on {n / (N - i):.0%} of days), worst fall {dd:.0%}, days up {np.mean(np.diff(t) > 0):.0%}, months down {np.mean(t[30::30] < t[:-30:30]):.0%}')
        i = at('2022-01-01'); print('  by year ' + '  '.join(f'{y} {stats(ch(go(T, at(f"{y}-01-01") if y > 2020 else a, min(N, at(f"{y + 1}-01-01")) - (at(f"{y}-01-01") if y > 2020 else a))[0]))[0]:+.0%}' for y in range(2020, 2027)))
