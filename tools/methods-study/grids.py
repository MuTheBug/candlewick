# Point and figure and Renko count in boxes, and where the boxes fall is arbitrary. This judges each rule
# on 16 positions of its boxes at once: every price times exp(k x 0.37%) moves them and changes nothing
# else, so a rule that depends on where they fall shows a wide spread.
#   python3 grids.py <panel dir> <funding dir> <prefix of trend_trades runs: <prefix>_0 .. _15> <hours per bar>
import sys
import numpy as np
import rules

rules.panel, rules.fund, rules.tf = sys.argv[1], sys.argv[2], int(sys.argv[4]); K = 16
names = None; runs = []
for k in range(K):
    rules.prefix = f'{sys.argv[3]}_{k}'; names = names or [l.split('\t')[0] for l in open(rules.prefix + '.names.txt').read().splitlines()]
    runs.append(rules.load())
print(f'== {rules.tf}h bars, {K} positions of the boxes: R a trade, all of them (t of the monthly average, trades each); the single runs from .. to')
for lab, top in (('20 biggest coins', 20), ('all coins', 10 ** 9)):
    print(f'-- {lab}')
    for r, name in enumerate(names):
        out = []
        for a, z in ((0, 48), (48, 83)):
            S = np.zeros(z - a); n = 0; tot = 0.0; each = []
            for rule, coin, mon, d, R, rank in runs:
                m = (rule == r) & (rank > 0) & (rank <= top) & (mon >= a) & (mon < z)
                S += np.bincount(mon[m] - a, R[m], z - a); n += m.sum(); tot += R[m].sum(); each.append(R[m].mean() if m.any() else 0.0)
            out.append(f'{tot / max(n, 1):+.3f} (t {S.mean() / S.std(ddof=1) * (z - a) ** .5:+.1f}, {n / K:5.0f}; {min(each):+.2f} .. {max(each):+.2f}, {sum(e > 0 for e in each)} of {K} up)')
        print(f'{name[:70]:70s} {out[0]} -> {out[1]}')
