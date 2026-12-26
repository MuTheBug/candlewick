# Systems as accounts, next to Echo and mixed with it. Prints 2020-04..2023-12 only.
#   python3 sysview.py <echo data dir> <systems.npz> [max gross]
import sys
import numpy as np
from book import Book, stats
from systems import scaled

B = Book(sys.argv[1]); z = np.load(sys.argv[2]); G = float(sys.argv[3]) if len(sys.argv) > 3 else 3.0
P, g, nm = z['pnl'], z['gross'], [str(x) for x in z['names']]
A = B.days('2020-04-03', '2023-12-31'); Y = [B.days(f'{y}-01-01' if y > 2020 else '2020-04-03', f'{y}-12-31') for y in range(2020, 2024)]
ec = B.run(B.trend); sh = lambda x, k=A: stats(x[k])[1]
f = lambda x: (lambda s: f'{s[0]:+5.0%} a year, Sharpe {s[1]:+.2f}, worst {s[2]:.0%}')(stats(x[A]))
print(f'{"Echo":40s} {f(ec)}  by year ' + ' '.join(f'{sh(ec, k):+.2f}' for k in Y))
Rk = []
for k, n in enumerate(nm):
    r = scaled(P[k], g=g[k], gross=G); Rk.append(r); m = (ec + r) / 2
    print(f'{n:40s} {f(r)}  by year ' + ' '.join(f'{sh(r, q):+.2f}' for q in Y) + f'  corr with Echo {np.corrcoef(r[A], ec[A])[0, 1]:+.2f}   half and half: {f(m)}')
R = np.array(Rk); c = np.corrcoef(R[:, A]); print('\ncorrelation between systems'); print('\n'.join(' '.join(f'{x:+.1f}' for x in row) for row in c))
al = R.mean(0); print(f'\nall systems, equal money: {f(al)}  by year ' + ' '.join(f'{sh(al, q):+.2f}' for q in Y) + f'   half with Echo: {f((ec + al) / 2)}')
