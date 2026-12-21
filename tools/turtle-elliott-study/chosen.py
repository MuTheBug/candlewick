# One rule per family, chosen by the best 2020-23 monthly t over every timeframe given, and
# how it did in 2024-26 (read once, after choosing):
#   python3 -I chosen.py 4:turtle4.tsv 24:turtle24.tsv 1:turtle1.tsv 4:elliott4.tsv ...
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from analyse import load, rows_for, stats, CH, TE

best = {}
for arg in sys.argv[1:]:
    tf, path = arg.split(':', 1)
    d = load(path)
    for fam in ('S1', 'S1filtered', 'S2', 'Soup', 'SoupPlus1', 'wave3', 'wave5', 'fivedone', 'abc', 'any'):
        rows = rows_for(d, fam)
        # Units added (the pyramid) are chosen on their own: they only run in the Lab.
        for key, sub in ((fam, [r for r in rows if 'units4' not in r['lab']]), (fam + ' 4 units', [r for r in rows if 'units4' in r['lab']])):
            sub = [r for r in sub if r['c']['n'] >= 100]  # at least 100 trades to choose on
            if sub and (key not in best or sub[0]['c']['t'] > best[key][1]['c']['t']):
                best[key] = (tf, sub[0])
for fam, (tf, r) in best.items():
    c, t = r['c'], r['t']
    print(f"{fam:18s} {tf:>2s}h {r['lab']:44s} 20-23 n={c['n']:6.0f} R={c['mean']:+.3f} t={c['t']:+.1f} || 24-26 "
          f"n={t['n']:6.0f} R={t['mean']:+.3f} t={t['t']:+.1f} win={t['win']:.0%} ctl {r['ct']['mean']:+.3f} "
          f"long {r['tl']['mean']:+.3f} short {r['ts']['mean']:+.3f}")
