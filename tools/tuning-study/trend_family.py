# The trend-following family of the library, as one fixed set (docs/tuning-study.md).
#
#   python3 -I trend_family.py <dir with lib24.npy lib4.npy lib1.npy and their .names.txt>
#
# The family is fixed by what the rules do, not by their results: entries that buy
# strength and sell weakness with no other filter (EMA crosses, Supertrend flips,
# Donchian breakouts, the Turtle systems with one unit). Every member trades every
# liquid coin. Shown per year and per side, with how many members made money.
import math, os, re, sys
import numpy as np

D = sys.argv[1]
FAMILY = re.compile(r'^(EMA \d+/\d+ cross|Supertrend|Donchian|Turtle System (1|2) (\(|filtered \())')


def t(x):
    x = np.asarray(x, float)
    return x.mean() / x.std(ddof=1) * math.sqrt(len(x)) if len(x) > 2 and x.std() > 0 else 0.0


for tf in ('24', '4', '1'):
    a = np.load(os.path.join(D, f'lib{tf}.npy')).astype(np.float64)
    names = [l.rstrip('\n').split('\t') for l in open(os.path.join(D, f'lib{tf}.names.txt'))]
    fam = [i for i, (nm, u) in enumerate(names) if int(u) == 1 and FAMILY.match(nm)]
    rest = [i for i, (nm, u) in enumerate(names) if int(u) == 1 and not FAMILY.match(nm)]
    print(f'== {tf}h bars: {len(fam)} trend rules (the other {len(rest)} shown for comparison)')
    for lab, idx in (('trend', fam), ('other', rest)):
        x = a[idx]
        n = x[..., 0].sum(1); r = x[..., 1].sum(1); nl = x[..., 3].sum(1); rl = x[..., 4].sum(1)  # (S, M)
        line = []
        for y in range(7):
            ms = slice(12 * y, min(12 * y + 12, 83))
            share = np.mean(r[:, ms].sum(1) > 0)
            line.append(f"{2020 + y}: {r[:, ms].sum() / n[:, ms].sum():+.3f} ({share:.0%})")
        print(f'  {lab:5s} R/trade by year (share of rules up): ' + '  '.join(line))
        for plab, ms in (('2020-23', slice(0, 48)), ('2024-26', slice(48, 83)), ('2020-26', slice(0, 83))):
            mon = r[:, ms].sum(0) / len(idx)   # R a month per rule, all coins
            ln = nl[:, ms].sum(); sn = n[:, ms].sum() - ln
            print(f'     {plab}: R/trade {r[:, ms].sum() / n[:, ms].sum():+.3f}, monthly t {t(mon):+.2f}, '
                  f'longs {rl[:, ms].sum() / ln:+.3f}, shorts {(r[:, ms].sum() - rl[:, ms].sum()) / sn:+.3f}, '
                  f'trades a month per rule {n[:, ms].sum() / len(idx) / (ms.stop - ms.start):.0f}')
