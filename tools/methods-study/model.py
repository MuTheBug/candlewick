# "All of them" as a fitted model: LightGBM and a ridge regression predict a signal's profit (R) from
# what every method says at that moment. Walk-forward inside 2020-23: each year is predicted by a model
# trained only on the years before it (minus the last 45 days). Prints 2021-23 only.
#   python3 -I model.py <mix dir> <hours per bar> [max volume rank] [threads] [final]      final = 2024-26
# Next to it: the same model without the twelve methods (only the trigger, trend, momentum,
# volatility, volume, rank, funding), and the best trigger picked on the same past data.
import sys
import numpy as np
import lightgbm as lgb

D, tf = sys.argv[1], int(sys.argv[2]); mr = int(sys.argv[3]) if len(sys.argv) > 3 else 20; TH = int(sys.argv[4]) if len(sys.argv) > 4 else 2
FINAL = len(sys.argv) > 5 and sys.argv[5] == "final"; YR = range(4, 7) if FINAL else range(1, 4); H0 = 35064 if FINAL else 8784; M0, M1 = (48, 83) if FINAL else (12, 48)
z = np.load(f'{D}/mix{tf}.npz'); hour = z['hour']; A = (hour < (60600 if FINAL else 35064)) & (z['rank'] <= mr)
trig, coin, hour, R, F = z['trig'][A], z['coin'][A], hour[A], z['R'][A].astype(np.float32), z['F'][A].astype(np.float32)
CUT = {1: 8784, 2: 17544, 3: 26304, 4: 35064, 5: 43848, 6: 52608, 7: 61368}                    # January 1st of 2021, 2022, ... in hours since 2020
names, trigs = [str(x) for x in z['names']], [str(x) for x in z['trigs']]
mon = ((np.datetime64('2020-01-01T00', 'h') + hour.astype('timedelta64[h]')).astype('datetime64[M]') - np.datetime64('2020-01', 'M')).astype(int)
plain = [i for i, n in enumerate(names) if n.split('@')[0] in ('ema200_side', 'ema200_dist', 'momentum20', 'funding_3d', 'rel_volume', 'atr_pct', 'atr_ratio', 'range20', 'log_rank')]
y = np.nanmean(R[:, 1:3], 1); ok = np.isfinite(y); EX = ('own', '2R', 'trail', 'exit')
P = dict(objective='regression', learning_rate=0.03, num_leaves=15, min_data_in_leaf=max(200, int(ok.sum() / 400)), feature_fraction=0.4, bagging_fraction=0.5, bagging_freq=1,
         lambda_l2=50.0, num_threads=TH, verbose=-1, seed=7, deterministic=True, force_row_wise=True)


def mt(r, m):
    k = np.isfinite(r); s = np.bincount(m[k], r[k], M1)[M0:M1]; return k.sum(), r[k].mean() if k.any() else 0.0, s.mean() / max(s.std(ddof=1), 1e-9) * (M1 - M0) ** .5


def dummies(cols):
    X = np.zeros((len(y), len(trigs) + len(cols)), np.float32); X[np.arange(len(y)), trig] = 1; X[:, len(trigs):] = F[:, cols]; return X


def predict(cols, kind):
    p = np.full(len(y), np.nan)
    for yr in YR:
        cut = CUT[yr]; tr = ok & (hour < cut - 45 * 24); te = (hour >= cut) & (hour < CUT[yr + 1])
        if kind == 'trees':
            X = np.column_stack([trig.astype(np.float32), F[:, cols]])
            b = lgb.train(P, lgb.Dataset(X[tr], y[tr], categorical_feature=[0]), num_boost_round=200); p[te] = b.predict(X[te])
        else:
            X = dummies(cols); m, s = X[tr].mean(0), X[tr].std(0) + 1e-6; Z = (X[tr] - m) / s; m0 = y[tr].mean()
            w = np.linalg.solve(Z.T @ Z + 0.02 * len(Z) * np.eye(Z.shape[1]), Z.T @ (y[tr] - m0)); p[te] = (X[te] - m) / s @ w + m0
    return p


t = mt(y, mon)
print(f'==== {tf}h, top {mr} coins, tested on {"2024-26" if FINAL else "2021-23"}: all {t[0]} signals make {y[hour >= H0].mean():+.3f}R')
T = hour >= H0; out = {}
for kind in ('ridge', 'trees'):
    for lab, cols in (('all twelve methods', list(range(len(names)))), ('without the methods', plain)):
        p = predict(cols, kind); out[(kind, lab)] = p
        print(f'{kind}, {lab}: correlation of forecast and result {np.corrcoef(p[T & ok], y[T & ok])[0, 1]:+.3f}')
        for sh in (0.05, 0.1, 0.2):
            k = np.zeros(len(y), bool)
            for yr in YR:
                q = mon // 12 == yr; k |= q & (p >= np.quantile(p[q], 1 - sh))       # the share is fixed in advance, the cut is the year's own
            s = [mt(R[k, e], mon[k]) for e in range(4)]
            print(f'   top {sh:4.0%}: n={k.sum():6d}  ' + '  '.join(f'{EX[e]} {s[e][1]:+.3f} (t {s[e][2]:+.1f})' for e in range(4)) + '   2R by year ' + ' '.join(f'{np.nanmean(R[k & (mon // 12 == q), 1]):+.2f}' for q in YR))
pick = np.zeros(len(y), bool)
for yr in YR:
    cut = CUT[yr]; tr = ok & (hour < cut - 45 * 24); q = mon // 12 == yr; sc = []
    for g in range(len(trigs)):
        k = tr & (trig == g)
        if k.sum() < 200: sc.append(-9); continue
        s = np.bincount(mon[k], y[k], 84)[:12 * yr]; sc.append(s.mean() / max(s.std(ddof=1), 1e-9))
    b = np.argsort(sc)[-3:]; pick |= q & np.isin(trig, b)
s = [mt(R[pick, e], mon[pick]) for e in range(4)]
print(f'the 3 best triggers of the years before: n={pick.sum()}  ' + '  '.join(f'{EX[e]} {s[e][1]:+.3f} (t {s[e][2]:+.1f})' for e in range(4)))
np.savez(f'{D}/pred{tf}_{mr}{"_final" if FINAL else ""}.npz', p=out[('trees', 'all twelve methods')], r=out[('ridge', 'all twelve methods')])
