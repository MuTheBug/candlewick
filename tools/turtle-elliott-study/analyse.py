# Choosing and testing tables for the Turtle and Elliott wave rules:
#   python3 -I analyse.py turtle4.tsv elliott4.tsv [...]
# For each family (Turtle: S1, S1filtered, S2, Soup, SoupPlus1; Elliott: wave3, wave5,
# fivedone, abc, any) the rules ranked by their 2020-23 monthly t (R per trade after costs,
# capped to [-3, +10]; RAW=1 uses uncapped R), and how the chosen ones did in 2024-26 next to
# their control (CONTROL: the same signals at a random later bar within 30 days). R counts the
# first unit's risk, so a rule that adds units makes and loses more R per trade.
import collections, math, os, sys

CLIP = os.environ.get('RAW') is None
CH, TE = range(0, 48), range(48, 84)


def load(path):
    d = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0.0, 0.0, 0]))
    for line in open(path).read().splitlines()[1:]:
        f = line.split('\t')
        lab, m, sd, n, s, s2, w = f[:7]
        if CLIP:
            s = f[7]
        a = d[lab][(int(m), int(sd))]
        a[0] += float(n); a[1] += float(s); a[2] += float(s2); a[3] += float(w)
    return d


def stats(cells, months, sides=(0, 1)):
    n = s = w = 0.0
    per = []
    for m in months:
        ms = 0.0
        for sd in sides:
            a = cells.get((m, sd))
            if a:
                n += a[0]; s += a[1]; w += a[3]; ms += a[1]
        per.append(ms)
    if n == 0:
        return dict(n=0, mean=0.0, t=0.0, win=0.0, sum=0.0)
    k = len(per)
    mu = sum(per) / k
    sd = math.sqrt(sum((x - mu) ** 2 for x in per) / max(1, k - 1))
    return dict(n=n, mean=s / n, t=mu / sd * math.sqrt(k) if sd > 0 else 0.0, win=w / n, sum=s)


def family(lab):
    p = lab.split(' ')
    return (p[0], p[1]) if p[1] in ('real', 'CONTROL') and not p[0].startswith('s') or p[0] in ('S1', 'S1filtered', 'S2', 'Soup', 'SoupPlus1') else (p[2], p[1])


def rows_for(d, fam):
    rows = []
    for lab, cells in d.items():
        f, kind = family(lab)
        if kind != 'real' or f != fam:
            continue
        ctl = lab.replace(' real ', ' CONTROL ')
        rows.append(dict(lab=lab, c=stats(cells, CH), t=stats(cells, TE), cc=stats(d.get(ctl, {}), CH),
                         ct=stats(d.get(ctl, {}), TE), tl=stats(cells, TE, (0,)), ts=stats(cells, TE, (1,))))
    rows.sort(key=lambda r: -r['c']['t'])
    return rows


if __name__ == '__main__':
    for path in sys.argv[1:]:
        d = load(path)
        print(f"\n===== {path}   R per trade after costs; t = monthly t-stat")
        for fam in ('S1', 'S1filtered', 'S2', 'Soup', 'SoupPlus1', 'wave3', 'wave5', 'fivedone', 'abc', 'any'):
            rows = rows_for(d, fam)
            if not rows:
                continue
            print(f"--- {fam}: top 3 of {len(rows)} by 2020-23 t")
            for r in rows[:3]:
                c, t = r['c'], r['t']
                print(f"  {r['lab']:44s} 20-23 n={c['n']:6.0f} R={c['mean']:+.3f} t={c['t']:+.1f} (ctl {r['cc']['mean']:+.3f})"
                      f" || 24-26 n={t['n']:6.0f} R={t['mean']:+.3f} t={t['t']:+.1f} win={t['win']:.0%} "
                      f"(ctl {r['ct']['mean']:+.3f}) long {r['tl']['mean']:+.3f} short {r['ts']['mean']:+.3f}")
            avg = lambda key, sub: sum(r[key][sub] for r in rows) / len(rows)
            print(f"  all {len(rows)}: 20-23 R {avg('c', 'mean'):+.3f} ctl {avg('cc', 'mean'):+.3f} | "
                  f"24-26 R {avg('t', 'mean'):+.3f} ctl {avg('ct', 'mean'):+.3f}")
