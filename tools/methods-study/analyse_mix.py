# Do the methods improve each other? Tables on 2020-23 only.
#   python3 -I analyse_mix.py <mix dir> <hours per bar> [max volume rank]
import sys
import numpy as np

D, tf = sys.argv[1], int(sys.argv[2]); mr = int(sys.argv[3]) if len(sys.argv) > 3 else 20
z = np.load(f'{D}/mix{tf}.npz', allow_pickle=False)
hour = z['hour']; A = hour < 35064                                  # 2024-01-01
trig, side, rank, coin = (z[k][A] for k in ('trig', 'side', 'rank', 'coin'))
R, C, F = z['R'][A].astype(np.float32), z['C'][A], z['F'][A]
names, trigs = [str(x) for x in z['names']], [str(x) for x in z['trigs']]
mon = ((np.datetime64('2020-01-01T00', 'h') + hour[A].astype('timedelta64[h]')).astype('datetime64[M]') - np.datetime64('2020-01', 'M')).astype(int)
EX = ('own', '2R', 'trail', 'exit')


def mt(r, m, w=None):                 # trades, mean R, monthly t of the summed R
    ok = np.isfinite(r); r, m = r[ok], m[ok]
    s = np.bincount(m, r, 48); return len(r), (r.mean() if len(r) else 0.0), s.mean() / max(s.std(ddof=1), 1e-9) * 48 ** .5


top = rank <= mr
print(f'==== {tf}h, coins ranked 1-{mr} by volume: each trigger, four exits: R (t)   [control R of the best exit]')
best = {}
for t, nm in enumerate(trigs):
    k = top & (trig == t)
    if k.sum() < 60: continue
    s = [mt(R[k, e], mon[k]) for e in range(4)]; b = int(np.argmax([x[2] for x in s])); best[t] = b
    print(f'{nm:46s} n={k.sum():6d} ' + '  '.join(f'{EX[e]} {s[e][1]:+.3f} ({s[e][2]:+.1f})' for e in range(4)) + f'   [{np.nanmean(C[k, b]):+.3f}]')

TREND = [i for i, n in enumerate(trigs) if any(n.startswith(p) for p in (
    'Point & figure: double', 'Point & figure: triple', 'Order flow: breakout', 'Ichimoku: tk', 'Ichimoku: three', 'Ichimoku: cloud', 'Gann: hilo',
    'Gann: swing', 'Dow: break', 'SMC/ICT: bos', 'SMC/ICT: choch', 'VSA: effort', 'Market profile: balance', 'Market profile: accept',
    'Renko: brick breakout', 'Renko: range', 'Breakout'))]
for lab, group in (('continuation triggers', TREND), ('reversal and pullback triggers', [i for i in range(len(trigs)) if i not in TREND])):
    k = top & np.isin(trig, group); r = np.nanmean(R[k][:, 1:3], 1); m = mon[k]; f = F[k]
    print(f'\n==== {tf}h {lab} together (2R and trail averaged): n={k.sum()}, R={np.nanmean(r):+.3f}. R when a reading agrees / is neutral / disagrees, '
          't of agree minus disagree by month, and by year')
    rows = []
    for q, nm in enumerate(names):
        x = f[:, q].astype(np.float32)
        if nm in ('rel_volume', 'atr_pct', 'atr_ratio', 'range20', 'log_rank'):
            md = np.median(x); a, d = x > md, x <= md; nm = nm + ' high'
        else:
            a, d = x > 0, x < 0
        if a.sum() < 200 or d.sum() < 200: continue
        na, nd = np.bincount(m[a], minlength=48), np.bincount(m[d], minlength=48)
        g = (na >= 5) & (nd >= 5)
        df = (np.bincount(m[a], r[a], 48)[g] / na[g] - np.bincount(m[d], r[d], 48)[g] / nd[g])
        t = df.mean() / df.std(ddof=1) * len(df) ** .5
        yr = [np.nanmean(r[a & (m // 12 == y)]) - np.nanmean(r[d & (m // 12 == y)]) for y in range(4)]
        n0 = ~a & ~d
        rows.append((t, nm, r[a].mean(), r[n0].mean() if n0.sum() > 50 else np.nan, r[d].mean(), a.mean(), yr))
    rows.sort(key=lambda x: -abs(x[0]))
    for t, nm, ra, r0, rd, sh, yr in rows[:26]:
        print(f'  {nm:26s} {ra:+.3f} / {r0:+.3f} / {rd:+.3f}  agrees {sh:4.0%}  t={t:+.1f}   ' + ' '.join(f'{y:+.2f}' for y in yr))
