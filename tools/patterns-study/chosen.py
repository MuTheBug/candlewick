# The chosen rule for each pattern family and how it did:
#   python3 -I chosen.py analyse.py r4.tsv r1.tsv r24.tsv
# Each family's rule is the one with the best 2020-23 monthly t on 4h bars (the first file);
# it is then shown unchanged for 2024-26 on every file, with both controls, and for 2024-26
# on 4h split into longs and shorts.
import importlib.util, sys

spec = importlib.util.spec_from_file_location('analyse', sys.argv[1])
an = importlib.util.module_from_spec(spec)
spec.loader.exec_module(an)
files = sys.argv[2:]
data = {f: an.load(f) for f in files}
choose = data[files[0]]


def fmt(s):
    return f"{s['mean']:+.3f} (t {s['t']:+.1f}, n {s['n']:.0f})"


for fam in ('wedge', 'triangle', 'double', 'hs', 'flag', 'any'):
    rows = an.rows_for(choose, fam)
    if not rows:
        continue
    r = rows[0]
    lab = r['lab']
    print(f"\n{fam}: {lab}")
    print(f"  chosen on 2020-23, 4h: R {fmt(r['c'])}  control {r['cc']['mean']:+.3f}  plain breakout {r['bc']['mean']:+.3f}")
    for f in files:
        d = data[f]
        cells = d.get(lab, {})
        t = an.stats(cells, an.TE)
        ct = an.stats(d.get(lab.replace(' real ', ' CONTROL '), {}), an.TE)
        bt = an.stats(d.get(lab.replace(' real ', ' BREAKOUT '), {}), an.TE)
        print(f"  2024-26 {f.split('/')[-1]:8s}: R {fmt(t)} win {t['win']:.0%}  control {ct['mean']:+.3f}  plain breakout {bt['mean']:+.3f}")
    d = data[files[0]]
    lo = an.stats(d.get(lab, {}), an.TE, sides=(0,))
    sh = an.stats(d.get(lab, {}), an.TE, sides=(1,))
    print(f"  2024-26 4h longs {fmt(lo)}  shorts {fmt(sh)}")
