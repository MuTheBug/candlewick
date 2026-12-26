# What the other methods add once Echo and the order-flow book share an account. Coin-against-coin
# books of every method (its daily readings averaged), and the signal systems of systems.py. All
# streams at equal risk, one volatility target. Prints 2020-04..2023-12 only.
#   python3 together.py <echo data dir> <book readings prefix> <panel dir> <systems.npz>
import sys
import numpy as np
from book import Book, stats
from books import GROUP, load
from flow import daily, ema
from flow2 import echo, ranks, raw, run, sides, unit
from systems import scaled

B, a, names, j = load(*sys.argv[1:4]); V, TB, K = daily(sys.argv[3], B); on = V > 0; r = np.where(on, (2 * TB - V) / np.where(on, V, 1), 0.0)
A = B.days('2020-04-03', '2023-12-31'); Y = [B.days(f'{y}-01-01' if y > 2020 else '2020-04-03', f'{y}-12-31') for y in range(2020, 2024)]; sh = lambda x, s=A: stats(x[s])[1]
f = lambda x: (lambda s: f'{s[0]:+6.0%} a year  Sharpe {s[1]:+.2f}  worst {s[2]:4.0%}')(stats(x[A])) + '  by year ' + ' '.join(f'{sh(x, q):+.2f}' for q in Y)
E = unit(B, echo(B)); mix = sum(ranks(B, ema(r, n, on)) for n in (10, 20, 30)) / 3; F = unit(B, raw(B, sides(B, mix, 3, .2), (3, 5, 8), 0))
ec = run(B, E, cap=1e9)[0]; ef = run(B, E + F, cap=1e9)[0]; print(f'{"Echo":46s} {f(ec)}\n{"Echo + order flow":46s} {f(ef)}\n')
print('coin-against-coin book of each method (all its daily and 4h readings, ranked and averaged): alone | added to Echo + order flow as a third equal part'); tot = 0; n12 = 0
for m in GROUP:
    ks = [k for k, n in enumerate(names) if any(n.startswith(p) for p in GROUP[m]) and not n.startswith('dow_market')]
    S = sum(np.nan_to_num(ranks(B, np.asarray(a[:, j, k], dtype=np.float64) + 1e-9 * B.trend)) for k in ks if np.any(a[:200, j, k]) or np.any(a[700:900, j, k]))
    S = np.where(B.elig & (B.iv > 0), S, np.nan); tot = tot + np.nan_to_num(ranks(B, S)); W = raw(B, sides(B, S, 3, .2), (3, 5, 8), 0); x = run(B, W)[0]; y = run(B, E + F + unit(B, W), cap=1e9)[0]
    print(f'  {m:16s} {f(x)}  | {f(y)}')
S = np.where(B.elig & (B.iv > 0), tot, np.nan); W = raw(B, sides(B, S, 3, .2), (3, 5, 8), 0); print(f'  {"ALL TWELVE":16s} {f(run(B, W)[0])}  | {f(run(B, E + F + unit(B, W), cap=1e9)[0])}')
z = np.load(sys.argv[4]); nm = [str(x) for x in z['names']]
print('\nsignal systems (separate trades with stops) next to them, returns mixed at equal risk:')


def vt(x, tv=0.8, lb=30):                                              # a return stream at the volatility target, one day late
    o = np.zeros_like(x); s = 0.0
    for t in range(len(x)):
        o[t] = x[t] * s; w = x[max(0, t - lb + 1):t + 1]; q = w.std(ddof=1) * 365 ** .5 if len(w) >= 15 else 0.0; s = min(3.0, tv / q) if q > 0 else 0.0
    return o


Rk = np.array([scaled(z['pnl'][k], g=z['gross'][k], gross=3.0) for k in range(len(nm))]); al = vt(Rk.mean(0))
for lab, x in [(n, Rk[k]) for k, n in enumerate(nm)] + [('ALL 18 systems', al)]:
    print(f'  {lab:40s} {f(x)}  | with Echo {f(vt((ec + x) / 2))}  | with both {f(vt((2 * ef + x) / 3))}')
