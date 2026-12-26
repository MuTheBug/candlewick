# The best bounce (or breakout) rules of each setting: python3 -I by_kind.py analyse.py bounce results.tsv [...]
import sys, collections, math
exec(open(sys.argv[1]).read().split("CH = range")[0])  # load() and stats() from analyse.py
CH = range(0, 48); TE = range(48, 84)
kind = sys.argv[2]
for tf in sys.argv[3:]:
    d = load(tf); print("=====", tf.split('/')[-1], kind)
    for fam in ('fib3', 'fib4', 'mtf2', 'mtf3', 'mtf4'):
        rows = []
        for lab, cells in d.items():
            if not lab.startswith(fam + ' real') or f' {kind} ' not in lab: continue
            pl = lab.replace(' real ', ' PLACEBO ')
            rows.append((stats(cells, CH)['t'], lab, stats(cells, CH), stats(cells, TE), stats(d[pl], CH), stats(d[pl], TE)))
        rows.sort(reverse=True)
        for ct, lab, c, t, pc, pt in rows[:2]:
            print(f"  {lab:40s} 20-23 R={c['mean']:+.3f} t={c['t']:+.1f} pl={pc['mean']:+.3f} || 24-26 n={t['n']:6.0f} R={t['mean']:+.3f} t={t['t']:+.1f} pl={pt['mean']:+.3f}")
