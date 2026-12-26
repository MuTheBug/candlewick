# One line per setup of the twelve methods: all its sizes and exits pooled, 2020-23 only (the years the
# choices were made on), on the 20 most traded coins, next to the same trades at a random bar in the 30
# days after. The appendix of docs/methods-study.md.
#   python3 setups.py <dir of alone.py's alone*.npy>
import sys
import numpy as np
import analyse_alone as A

for tf in (24, 4, 1):
    a, v = A.load(tf); M = [(x[0], x[1]) for x in v]
    print(f'== {tf}h bars: R a trade (monthly t) and the control; all trades | with the EMA 200 trend')
    for s in dict.fromkeys(M):
        k = np.array([m == s for m in M]); out = []
        for f in ('all', 'with EMA200'):
            x = A.cell(a[k], f, 'top 20', A.CH).sum(0)                  # month, real|control, field
            n = x[:, 0, 0].sum(); R = x[:, 0, 1].sum() / max(n, 1); c = x[:, 1, 1].sum() / max(x[:, 1, 0].sum(), 1)
            out.append(f'{R:+.3f} (t {A.tstat(x[:, 0, 1]):+.1f}), control {c:+.3f}, {n / k.sum():6.0f} trades')
        if n > 0: print(f'{s[0]:15s} {s[1]:25s} ' + ' | '.join(out))
