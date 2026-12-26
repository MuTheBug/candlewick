# "All of them": profit per trade by how many of the twelve methods agree with the trade, and the best
# single confirmation for every trigger. Prints 2020-23 only.
#   python3 -I votes.py <mix dir> <hours per bar> [max volume rank]
import sys
import numpy as np

D, tf = sys.argv[1], int(sys.argv[2]); mr = int(sys.argv[3]) if len(sys.argv) > 3 else 20
z = np.load(f'{D}/mix{tf}.npz'); hour = z['hour']; A = (hour < 35064) & (z['rank'] <= mr)
trig, R, F = z['trig'][A], z['R'][A], z['F'][A].astype(np.float32)
names, trigs = [str(x) for x in z['names']], [str(x) for x in z['trigs']]
mon = ((np.datetime64('2020-01-01T00', 'h') + hour[A].astype('timedelta64[h]')).astype('datetime64[M]') - np.datetime64('2020-01', 'M')).astype(int)
VOTE = {'SMC/ICT': 'smc_trend', 'Market profile': 'amt_value', 'Dow': 'dow_trend', 'Harmonics': 'harmonic', 'Gann': 'gann_swing', 'VSA': 'vsa_pressure',
        'Ichimoku': 'ichi_score', 'Point & figure': 'pnf_signal', 'Pitchfork': 'fork_place', 'Wolfe': 'wolfe', 'Renko': 'renko_trend', 'Order flow': 'flow_trend'}
HT = {1: ('', '@4h', '@24h'), 4: ('', '@24h'), 24: ('',)}[tf]
REV = ('SMC/ICT: order', 'SMC/ICT: fair', 'SMC/ICT: sweep', 'SMC/ICT: prior', 'SMC/ICT: ict', 'SMC/ICT: ote', 'Harmonics', 'Wolfe', 'VSA: spring', 'VSA: no', 'VSA: stop',
       'Market profile: 80', 'Market profile: fail', 'Market profile: value', 'Gann: square', 'Gann: 50', 'Dow: higher', 'Pitchfork', 'Order flow: abs', 'Order flow: cvd',
       'Point & figure: pull', 'Ichimoku: kij', 'Renko: brick pull', 'Order flow: flow')
cont = np.array([not n.startswith(REV) for n in trigs])


def mt(r, m):
    ok = np.isfinite(r); s = np.bincount(m[ok], r[ok], 48); return ok.sum(), r[ok].mean() if ok.any() else 0.0, s.mean() / max(s.std(ddof=1), 1e-9) * 48 ** .5


y = np.nanmean(R[:, 1:3], 1)
for h in HT:
    v = sum(np.sign(np.where(np.abs(F[:, names.index(q + h)]) < 1e-3, 0, F[:, names.index(q + h)])) for q in VOTE.values())
    for lab, g in (('continuation', cont[trig]), ('reversal/pullback', ~cont[trig])):
        print(f'{tf}h {lab} triggers, net votes of the 12 methods read on {h[1:] or str(tf) + "h"}:')
        for a, b in ((-12, -5), (-4, -3), (-2, -1), (0, 0), (1, 2), (3, 4), (5, 6), (7, 12)):
            k = g & (v >= a) & (v <= b); n, r, t = mt(y[k], mon[k])
            if n > 100: print(f'   {a:+d}..{b:+d}: n={n:6d} R={r:+.3f} t={t:+.1f}')
print(f'\n{tf}h, one confirmation from another reading (top {mr}): best 25 of all trigger x reading x exit by t, all four years positive')
EX = ('own', '2R', 'trail', 'exit'); rows = []; tried = 0
for t, nm in enumerate(trigs):
    k0 = trig == t
    if k0.sum() < 300: continue
    f, r, m = F[k0], R[k0], mon[k0]
    for q, fn in enumerate(names):
        x = f[:, q]
        a = x > np.median(x) if fn in ('rel_volume', 'atr_ratio', 'range20') else (x < np.median(x) if fn in ('atr_pct', 'log_rank') else x > 0)
        if a.sum() < 200 or a.mean() > 0.97: continue
        for e in range(4):
            n, mu, tt = mt(r[a, e], m[a]); tried += 1
            yr = [np.nanmean(r[a & (m // 12 == w), e]) for w in range(4)]
            if min(yr) > 0: rows.append((tt, nm, fn, EX[e], n, mu, yr, mt(r[:, e], m)[1:]))
rows.sort(key=lambda x: -x[0]); print(f'({tried} combinations tried)')
for tt, nm, fn, e, n, mu, yr, b in rows[:25]:
    print(f'  {nm:42s} + {fn:22s} {e:5s} n={n:5d} R={mu:+.3f} t={tt:+.1f}  (without: {b[0]:+.3f}, {b[1]:+.1f})  ' + ' '.join(f'{x:+.2f}' for x in yr))
