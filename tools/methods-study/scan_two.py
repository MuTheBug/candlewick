# Trying to break the scan on two rules (Ichimoku TK cross, Gann HiLo with the cloud) instead of the 55
# trend rules: by year, by how many pairs are traded, by how many coins are scanned, month by month
# against each other. Same walk-forward as scan_pool.py; funding not charged.
#   python3 -I scan_two.py <dir with library_scan's lib24.npy, lib4.npy and names> <panel dir with qv.npy>
import datetime as dt
import itertools, os, re, sys
import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tuning-study'))
D, P = sys.argv[1], sys.argv[2]
import walkforward as wf  # noqa: E402
wf.D = D
TREND = re.compile(r'^\d+h (EMA \d+/\d+ cross|Supertrend|Donchian|Turtle System (1|2) (\(|filtered \())')
TWO = re.compile(r'^\d+h (Ichimoku TK|Gann HiLo)')
EIGHT = re.compile(r'^\d+h (Ichimoku TK|Market profile acc|Gann HiLo|Renko 20|Pitchfork Hag|Point and figure|VSA effort|Smart-money)')
qv = np.load(os.path.join(P, 'qv.npy'), mmap_mode='r'); T0 = 1577836800
rank = np.full((84, qv.shape[1]), 10 ** 6)
for m in range(1, 84):
    s = int((dt.datetime(2020 + m // 12, m % 12 + 1, 1, tzinfo=dt.timezone.utc).timestamp() - T0) // 3600)
    v = np.nan_to_num(np.asarray(qv[max(0, s - 720):s], float)).sum(0); o = np.argsort(-v); rank[m, o] = np.arange(len(o))
X, N = [], []
for tf in ('4', '24'):
    a, names = wf.load(tf); X.append(a); N += names
X = np.concatenate(X); pools = {k: np.array([bool(r.match(n)) for n in N]) for k, r in (('trend rules', TREND), ('two cloud rules', TWO), ('eight rules', EIGHT))}
WAYS = list(itertools.product(('meanR', 'tTrade'), (12, 24, 36))); ALL = list(wf.A_MONTHS) + list(wf.B_MONTHS)
for coins in (10, 20, 50):
    mask = (rank.T < coins).astype(float)[None, :, :]; print(f'== the {coins} most traded coins, 4h and daily bars; mean of 6 ways of choosing')
    for pick in (3, 5, 0):
        S = {}
        for lab, k in pools.items():
            F, cum, glob = wf.prepare(X[k]); prep = (tuple(f * mask for f in F), cum, glob)
            runs = [wf.run(prep, 'scan', sc, look, pick) for sc, look in WAYS]
            S[lab] = np.array([[(q[m][0], q[m][1]) for m in ALL] for q in runs])                    # way, month, (trades, R)
            f = lambda a, z: (S[lab][:, a:z, 1].sum(1) / np.maximum(S[lab][:, a:z, 0].sum(1), 1)).mean()
            t = lambda a, z: np.mean([wf.tstat(w[a:z, 1]) for w in S[lab]])
            yr = ' '.join(f'{f(12 * y, min(12 * y + 12, len(ALL))):+.2f}' for y in range(5))
            b = S[lab][:, 24:]; print(f'  {"all that pass" if not pick else f"{pick} pairs":13s} {lab:16s} 2022-23 {f(0, 24):+.3f} (t {t(0, 24):+.1f}) -> 2024-26 {f(24, 59):+.3f} (t {t(24, 59):+.1f}, {b[:, :, 0].sum(1).mean():.0f} trades, {b[:, :, 1].sum(1).mean():+.0f}R)   2022..2026 {yr}   months up {np.mean(b[:, :, 1] > 0):.0%}')
        for lab in ('two cloud rules', 'eight rules'):
            d = S[lab][:, :, 1] - S['trend rules'][:, :, 1]
            print(f'  {"":13s} {lab} minus trend rules, R a month: 2022-23 {d[:, :24].mean():+.2f} (t {np.mean([wf.tstat(w[:24]) for w in d]):+.1f}), 2024-26 {d[:, 24:].mean():+.2f} (t {np.mean([wf.tstat(w[24:]) for w in d]):+.1f}), better in {np.mean(d[:, 24:].sum(1) > 0) * 6:.0f} of 6 ways')
