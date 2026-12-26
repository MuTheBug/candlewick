# The methods as filters on the app's 55 trend rules: every trade of the rules (trend_trades), split by
# what each method said at the close of the signal bar. Prints 2020-23 only.
#   python3 filters.py <trend_trades prefix> <hours per bar> <state panel prefix> <1D state panel prefix> [max rank]
import sys
import numpy as np


def load(prefix, tf, st, st24, rank=20):
    X = np.fromfile(prefix + '.bin', dtype=np.float32).reshape(-1, 9); z = np.load(st + '_px.npz')
    rule, coin = X[:, 0].astype(int), X[:, 1].astype(int); b = (X[:, 2] / tf).round().astype(int); e = (X[:, 3] / tf).astype(int); x = (X[:, 4] / tf).astype(int)
    k = (z['rank'][b, coin] <= rank) & z['liq'][b, coin]; rule, coin, b, e, x = (q[k] for q in (rule, coin, b, e, x)); X = X[k]
    d = np.where(X[:, 5] > 0, 1, -1); F = np.vstack([np.zeros((1, z['F'].shape[1])), np.cumsum(z['F'].astype(np.float64), 0)])
    R = X[:, 6] - d * (F[np.minimum(x + 1, len(F) - 1), coin] - F[e, coin]) / X[:, 7]            # funding
    S = np.load(st + '.npy', mmap_mode='r'); nm = open(st + '.txt').read().split('\n')[:-1]
    A = np.asarray(S[b, coin]); names = list(nm)
    if tf < 24:
        D = np.load(st24 + '.npy', mmap_mode='r'); q = (b + 1) * tf // 24 - 1; A = np.hstack([A, np.asarray(D[q, coin])]); names += [n + '@1D' for n in nm]
    mon = ((np.datetime64('2020-01-01T00', 'h') + X[:, 2].astype('timedelta64[h]')).astype('datetime64[M]') - np.datetime64('2020-01', 'M')).astype(int)
    return dict(rule=rule, coin=coin, bar=b, d=d, R=np.clip(R, -3, 10), S=A * d[:, None], names=names, mon=mon, hour=X[:, 2], exit=X[:, 4], stop=X[:, 7])


def mt(r, m, n=48):
    s = np.bincount(m, r, n); return len(r), r.mean() if len(r) else 0.0, s.mean() / max(s.std(ddof=1), 1e-9) * n ** .5


if __name__ == '__main__':
    tf = int(sys.argv[2]); T = load(sys.argv[1], tf, sys.argv[3], sys.argv[4], int(sys.argv[5]) if len(sys.argv) > 5 else 20)
    A = T['hour'] < 35064; R, S, m = T['R'][A], T['S'][A], T['mon'][A]
    n, r, t = mt(R, m); print(f'{tf}h trend rules, no filter: n={n} R={r:+.3f} t={t:+.1f}   by year ' + ' '.join(f'{R[m // 12 == y].mean():+.3f}' for y in range(4)))
    rows = []
    for q, nm in enumerate(T['names']):
        s = S[:, q]; a, o = s > 0, s < 0
        if a.sum() < 500 or o.sum() < 500: continue
        ca, co = np.bincount(m[a], minlength=48), np.bincount(m[o], minlength=48); g = (ca > 20) & (co > 20)
        d = np.bincount(m[a], R[a], 48)[g] / ca[g] - np.bincount(m[o], R[o], 48)[g] / co[g]
        yr = [R[a & (m // 12 == y)].mean() for y in range(4)]
        rows.append((d.mean() / d.std(ddof=1) * len(d) ** .5, nm, mt(R[a], m[a]), R[s == 0].mean() if (s == 0).sum() > 200 else np.nan, R[o].mean(), a.mean(), yr))
    rows.sort(key=lambda x: -x[0]); k = np.array([x[0] for x in rows])
    print(f'{len(rows)} readings: t of agree minus disagree above +2: {np.mean(k > 2):.0%}, below -2: {np.mean(k < -2):.0%}')
    for t, nm, a, z, o, sh, yr in rows[:28] + rows[-6:]:
        print(f'  {nm:28s} agrees {a[1]:+.3f} (t {a[2]:+.1f}, {sh:4.0%} of trades)  silent {z:+.3f}  disagrees {o:+.3f}   t of the gap {t:+.1f}   agrees by year ' + ' '.join(f'{y:+.2f}' for y in yr))
