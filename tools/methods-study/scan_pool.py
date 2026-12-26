# Should the Auto Trader's default scan ("Trend rules only", 4h and daily bars) also search the rules of
# the twelve methods that passed? The walk-forward test that set that default (../tuning-study), with and
# without them, on the 20 coins most traded in the month before.
#   python3 -I scan_pool.py <dir with library_scan's lib24.npy, lib4.npy and names> <panel dir with qv.npy>
# With frozen_cells.py's files in the same directory it adds the fair version: all twelve choices of
# 2020-23, the ones that failed later included.
import datetime as dt
import itertools, os, re, sys
import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tuning-study'))
D, P = sys.argv[1], sys.argv[2]
import walkforward as wf  # noqa: E402
wf.D = D
TREND = re.compile(r'^\d+h (EMA \d+/\d+ cross|Supertrend|Donchian|Turtle System (1|2) (\(|filtered \())')
NEW = re.compile(r'^\d+h (Ichimoku TK|Market profile acc|Gann HiLo|Renko 20|Pitchfork Hag|Point and figure|VSA effort|Smart-money)')
qv = np.load(os.path.join(P, 'qv.npy'), mmap_mode='r')
T0 = 1577836800
rank = np.full((84, qv.shape[1]), 10 ** 6)
for m in range(1, 84):
    s = int((dt.datetime(2020 + m // 12, m % 12 + 1, 1, tzinfo=dt.timezone.utc).timestamp() - T0) // 3600)
    v = np.nan_to_num(np.asarray(qv[max(0, s - 720):s], float)).sum(0); o = np.argsort(-v); rank[m, o] = np.arange(len(o))
mask = (rank.T < 20).astype(float)[None, :, :]
X, N = [], []
for tf in ('4', '24'):
    a, names = wf.load(tf); X.append(a); N += names
D2 = np.concatenate([np.load(f'{D}/frz{tf}.npy').astype(np.float64) for tf in ('4', '24')]) if os.path.exists(f'{D}/frz4.npy') else None      # frozen_cells.py
X = np.concatenate(X); four = np.array([n.startswith('4h') for n in N]); tr = np.array([bool(TREND.match(n)) for n in N]); nw = np.array([bool(NEW.match(n)) for n in N]); two = np.array([bool(re.match(r'^\d+h (Ichimoku TK|Gann HiLo)', n)) for n in N])      # the two with the best t on 4h in 2020-23
print(f'{tr.sum() // 2} trend rules, {nw.sum() // 2} rules of the methods; R a trade (t over months), funding not charged')
for bars, b in (('4h', four), ('daily', ~four), ('4h and daily together, as the default scan', four | ~four)):
    print(f'== {bars}')
    for lab, pool in (('trend rules', tr), ('the methods\' rules', nw), ('both', tr | nw), ('TK cross and HiLo', two), ('trend rules + those', tr | two), ('all twelve frozen', None)):
        if pool is None and D2 is None: continue
        F, cum, glob = wf.prepare(X[b & pool] if pool is not None else D2[:12] if bars == '4h' else D2[12:] if bars == 'daily' else D2); F = tuple(f * mask for f in F); prep = (F, cum, glob); n, r, r2, nl, rl = F
        res = {m: (n[:, :, m].sum(), r[:, :, m].sum(), r2[:, :, m].sum(), rl[:, :, m].sum(), r[:, :, m].sum() - rl[:, :, m].sum()) for m in list(wf.A_MONTHS) + list(wf.B_MONTHS)}
        z = [(wf.summary(res, q)['R'], wf.summary(res, q)['t']) for q in (wf.A_MONTHS, wf.B_MONTHS)]
        pk = []
        for unit, sc, look in itertools.product(('scan', 'coinbest'), ('meanR', 'tTrade'), (12, 24, 36)):
            q = wf.run(prep, unit, sc, look, 0); pk.append([wf.summary(q, wf.A_MONTHS)[k] for k in ('R', 't', 'n')] + [wf.summary(q, wf.B_MONTHS)[k] for k in ('R', 't', 'n')])
        pk = np.array(pk); s, c = pk[:6], pk[6:]
        print(f'  {lab:20s} no picking {z[0][0]:+.3f} (t {z[0][1]:+.1f}) -> {z[1][0]:+.3f} (t {z[1][1]:+.1f});  picked as the scan does (mean of 6 ways) '
              f'{s[:, 0].mean():+.3f} (t {s[:, 1].mean():+.1f}) -> {s[:, 3].mean():+.3f} (t {s[:, 4].mean():+.1f}, {s[:, 5].mean():.0f} trades, {np.sum(s[:, 3] > 0)} of 6 up);  '
              f'each coin\'s best {c[:, 0].mean():+.3f} -> {c[:, 3].mean():+.3f} (t {c[:, 4].mean():+.1f})')
