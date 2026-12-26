# The trend rules on the most traded coins only, as the Auto Trader trades them (docs/tuning-study.md).
#
#   python3 -I liquid.py <dir with lib24.npy lib4.npy and their .names.txt> <panel dir with qv.npy>
#
# Each month the coins are ranked by their quote volume over the 30 days before it; only the
# top K are traded that month (choosing may read any coin's past). Shown per year, then the
# walk-forward choosing (as in walkforward.py) on the 20 most traded coins: picking each
# coin's best rule out of the trend rules, or out of everything, against no picking at all.
import datetime as dt
import itertools, math, os, re, sys
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import walkforward as wf  # noqa: E402

D, P = sys.argv[1], sys.argv[2]
wf.D = D
FAMILY = re.compile(r'^(EMA \d+/\d+ cross|Supertrend|Donchian|Turtle System (1|2) (\(|filtered \())')
T0 = 1577836800


def t(x):
    x = np.asarray(x, float)
    return x.mean() / x.std(ddof=1) * math.sqrt(len(x)) if len(x) > 2 and x.std() > 0 else 0.0


qv = np.load(os.path.join(P, 'qv.npy'), mmap_mode='r')
starts = [int((dt.datetime(2020 + m // 12, m % 12 + 1, 1, tzinfo=dt.timezone.utc).timestamp() - T0) // 3600) for m in range(84)]
rank = np.full((84, qv.shape[1]), 10 ** 6)
for m in range(1, 84):
    s = starts[m]
    v = np.nan_to_num(np.asarray(qv[max(0, s - 720):s], float)).sum(0)
    o = np.argsort(-v)
    rank[m, o] = np.arange(len(o))

for tf in ('24', '4'):
    cells, names = wf.load(tf)
    fam = [i for i, nm in enumerate(names) if FAMILY.match(nm.split(' ', 1)[1])]
    print(f'== {tf}h bars, {len(fam)} trend rules')
    x = cells[fam]
    for K in (10, 20, 50, 100, 10 ** 6):
        y = x * (rank.T < K).astype(float)[None, :, :, None]
        n, r, nl, rl = (y[..., k].sum((0, 1)) for k in (0, 1, 3, 4))
        parts = []
        for lab, ms in (('2020-23', slice(1, 48)), ('2024-26', slice(48, 83))):
            parts.append(f'{lab} R/trade {r[ms].sum() / n[ms].sum():+.3f} (t {t(r[ms]):+.2f}; longs {rl[ms].sum() / nl[ms].sum():+.3f}, '
                         f'shorts {(r[ms].sum() - rl[ms].sum()) / (n[ms].sum() - nl[ms].sum()):+.3f})')
        years = ' '.join(f'{r[12 * k:12 * k + 12].sum() / max(n[12 * k:12 * k + 12].sum(), 1):+.2f}' for k in range(7))
        print(f'  top {K if K < 10 ** 6 else "all"}: ' + '; '.join(parts) + f'; by year 2020-26: {years}')
    for setname, idx in (('trend rules', fam), ('everything', list(range(len(names))))):
        fields, cum, glob = wf.prepare(cells[idx])
        mask = (rank.T < 20).astype(float)[None, :, :]
        fields = tuple(f * mask for f in fields)   # only the top 20 are traded; the choosing reads every coin's past
        prep = (fields, cum, glob)
        n, r, r2, nl, rl = fields
        res = {m: (n[:, :, m].sum(), r[:, :, m].sum(), r2[:, :, m].sum(), rl[:, :, m].sum(), r[:, :, m].sum() - rl[:, :, m].sum())
               for m in list(wf.A_MONTHS) + list(wf.B_MONTHS)}
        print(f'  top 20, {setname}, no picking:\n     2022-23 {wf.fmt(wf.summary(res, wf.A_MONTHS))}\n     2024-26 {wf.fmt(wf.summary(res, wf.B_MONTHS))}')
        for unit, sc, look in itertools.product(('scan', 'coinbest'), ('meanR', 'tTrade'), (12, 24, 36)):
            res = wf.run(prep, unit, sc, look, 0)
            a, b = wf.summary(res, wf.A_MONTHS), wf.summary(res, wf.B_MONTHS)
            print(f'     picking {unit:8s} {sc:6s} {look:2d} months: 2022-23 R/trade {a["R"]:+.3f} t {a["t"]:+.2f} n {a["n"]:5.0f}'
                  f' | 2024-26 R/trade {b["R"]:+.3f} t {b["t"]:+.2f} n {b["n"]:5.0f}')
