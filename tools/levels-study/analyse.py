# Choosing and testing table for each level setting: python3 -I analyse.py results.tsv [...]
# RAW=1 uses uncapped R.
import sys, collections, math, os
CLIP = os.environ.get('RAW') is None
def load(f):
    d = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0.0, 0.0, 0]))
    for line in open(f).read().splitlines()[1:]:
        f_ = line.split('\t'); lab, m, sd, n, s, s2, w = f_[:7]
        if len(f_) > 7 and CLIP: s = f_[7]
        a = d[lab][(int(m), int(sd))]
        a[0] += float(n); a[1] += float(s); a[2] += float(s2); a[3] += float(w)
    return d
def stats(cells, months, sides=(0, 1)):
    n = s = w = 0.0; per = []
    for m in months:
        ms = 0.0
        for sd in sides:
            a = cells.get((m, sd))
            if a: n += a[0]; s += a[1]; w += a[3]; ms += a[1]
        per.append(ms)
    if n == 0: return dict(n=0, mean=0, t=0, win=0, perYear=0)
    k = len(per); mu = sum(per) / k; sd = math.sqrt(sum((x - mu) ** 2 for x in per) / max(1, k - 1))
    return dict(n=n, mean=s / n, t=mu / sd * math.sqrt(k) if sd > 0 else 0, win=w / n, perYear=s / (k / 12))
CH = range(0, 48); TE = range(48, 84)
for tf in sys.argv[1:]:
    d = load(tf)
    print(f"\n===== {tf}")
    for fam in ('fib3', 'fib4', 'mtf2', 'mtf3', 'mtf4'):
        rows = []
        for lab, cells in d.items():
            if not lab.startswith(fam + ' real'): continue
            pl = lab.replace(' real ', ' PLACEBO ')
            c, t = stats(cells, CH), stats(cells, TE)
            pc, pt = stats(d.get(pl, {}), CH), stats(d.get(pl, {}), TE)
            rows.append((c['t'], lab, c, t, pc, pt))
        rows.sort(reverse=True)
        print(f"--- {fam}: top 4 by 2020-23 monthly t (of {len(rows)})   [R per trade after costs]")
        for ct, lab, c, t, pc, pt in rows[:4]:
            print(f"  {lab[len(fam)+6:]:32s} 20-23 n={c['n']:6.0f} R={c['mean']:+.3f} t={c['t']:+.1f} | placebo R={pc['mean']:+.3f} || 24-26 n={t['n']:6.0f} R={t['mean']:+.3f} t={t['t']:+.1f} win={t['win']:.0%} | placebo R={pt['mean']:+.3f} t={pt['t']:+.1f}")
        # average over all configs: real minus placebo
        dc = [r[2]['mean'] - r[4]['mean'] for r in rows]; dt = [r[3]['mean'] - r[5]['mean'] for r in rows]
        mc = [r[2]['mean'] for r in rows]; mt = [r[3]['mean'] for r in rows]
        if rows: print(f"  all {len(rows)} configs: mean R 20-23 {sum(mc)/len(mc):+.3f} (real-placebo {sum(dc)/len(dc):+.3f}); 24-26 {sum(mt)/len(mt):+.3f} (real-placebo {sum(dt)/len(dt):+.3f})")
