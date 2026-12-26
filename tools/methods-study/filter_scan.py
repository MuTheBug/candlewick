# The filters inside the Auto Trader's default scan ("Trend rules only", 4h and daily bars): the
# walk-forward test of ../tuning-study on the 55 trend rules with and without one more condition to
# enter (filtered_rules.cpp), on the 20 coins most traded in the month before. Funding not charged.
#   python3 -I filter_scan.py <dir with <filter>.4.bin and <filter>.24.bin of trend_trades> <panel dir> <filter> ...
#   a + b as one filter name: both sets of rules in the pool
import datetime as dt
import itertools, os, sys
import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tuning-study'))
D, P, WHICH = sys.argv[1], sys.argv[2], sys.argv[3:]
import walkforward as wf  # noqa: E402
qv = np.load(os.path.join(P, 'qv.npy'), mmap_mode='r'); N = qv.shape[1]
T0 = 1577836800
rank = np.full((84, N), 10 ** 6)
for m in range(1, 84):
    s = int((dt.datetime(2020 + m // 12, m % 12 + 1, 1, tzinfo=dt.timezone.utc).timestamp() - T0) // 3600)
    v = np.nan_to_num(np.asarray(qv[max(0, s - 720):s], float)).sum(0); o = np.argsort(-v); rank[m, o] = np.arange(len(o))
mask = (rank.T < 20).astype(float)[None, :, :]


def cells(f, tf):
    """(55 rules, coins, months of entry, 6): trades, R, R^2, longs, long R, wins, as library_scan writes them."""
    X = np.fromfile(f'{D}/{f}.{tf}.bin', dtype=np.float32).reshape(-1, 9)
    rule, coin = X[:, 0].astype(int), X[:, 1].astype(int); S = 55
    mo = (np.datetime64('2020-01-01T00', 'h') + X[:, 3].astype(int)).astype('datetime64[M]').astype(int) - 600
    R = np.clip(X[:, 6].astype(float), -3, 10); up = X[:, 5] > 0; q = (rule * N + coin) * 84 + mo
    return np.stack([np.bincount(q, w, S * N * 84).reshape(S, N, 84) for w in (np.ones(len(R)), R, R * R, up * 1.0, up * R, (R > 0) * 1.0)], -1)


C = {(f, tf): cells(f, tf) for w in WHICH for f in w.split('+') for tf in (4, 24)}
for bars, tfs in (('4h', (4,)), ('daily', (24,)), ('4h and daily together, as the default scan', (4, 24))):
    print(f'== {bars}: R a trade (t over months), 2022-23 -> 2024-26')
    for w in WHICH:
        F, cum, glob = wf.prepare(np.concatenate([C[(f, tf)] for f in w.split('+') for tf in tfs])); F = tuple(f * mask for f in F); prep = (F, cum, glob); n, r, r2, nl, rl = F
        res = {m: (n[:, :, m].sum(), r[:, :, m].sum(), r2[:, :, m].sum(), rl[:, :, m].sum(), r[:, :, m].sum() - rl[:, :, m].sum()) for m in list(wf.A_MONTHS) + list(wf.B_MONTHS)}
        z = [(wf.summary(res, q)['R'], wf.summary(res, q)['t']) for q in (wf.A_MONTHS, wf.B_MONTHS)]; pk, tot = [], []
        for unit, sc, look in itertools.product(('scan', 'coinbest'), ('meanR', 'tTrade'), (12, 24, 36)):
            q = wf.run(prep, unit, sc, look, 0); pk.append([wf.summary(q, wf.A_MONTHS)[k] for k in ('R', 't', 'n')] + [wf.summary(q, wf.B_MONTHS)[k] for k in ('R', 't', 'n')])
        pk = np.array(pk); s, c = pk[:6], pk[6:]
        print(f'  {w:14s} no picking {z[0][0]:+.3f} (t {z[0][1]:+.1f}) -> {z[1][0]:+.3f} (t {z[1][1]:+.1f});  picked as the scan does (mean of 6 ways) '
              f'{s[:, 0].mean():+.3f} (t {s[:, 1].mean():+.1f}, {s[:, 2].mean():.0f}) -> {s[:, 3].mean():+.3f} (t {s[:, 4].mean():+.1f}, {s[:, 5].mean():.0f} trades, {(s[:, 3] * s[:, 5]).mean():+.0f}R in all, {np.sum(s[:, 3] > 0)} of 6 up);  '
              f'each coin\'s best {c[:, 0].mean():+.3f} -> {c[:, 3].mean():+.3f} (t {c[:, 4].mean():+.1f}, {(c[:, 3] * c[:, 5]).mean():+.0f}R)')
