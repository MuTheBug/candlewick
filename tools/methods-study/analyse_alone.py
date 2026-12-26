# Tables for the setups traded on their own.
#   python3 -I analyse_alone.py <dir of alone*.npy>            choosing: 2020-23 only
#   python3 -I analyse_alone.py <dir> final <picks.json>       the frozen picks on 2024-26
# R = profit per trade in units of the money risked, after fees, slippage and funding, capped to
# [-3, 10]. t = monthly t-statistic of the summed R. "ctl" = the same trades at a random bar in the
# 30 days after.
import json, os, sys
import numpy as np

D = sys.argv[1]
CH, TE = slice(0, 48), slice(48, 83)
FILT = {'all': (0, 1, 2), 'with EMA200': (1,), 'against EMA200': (2,)}
UNIV = {'all coins': (0, 1), 'top 20': (1,)}


def load(tf):
    a = np.load(f'{D}/alone{tf}.npy').astype(np.float64)
    v = [l.split('\t') for l in open(f'{D}/alone{tf}.txt').read().splitlines()]
    return a, v


def cell(a, f, u, months, side=(0, 1)):
    """[variant, month, real|control, field] summed over the chosen filter and coins."""
    x = a[:, months][:, :, list(side)].sum(2)
    x = x[:, :, list(FILT[f])].sum(2)
    return x[:, :, list(UNIV[u])].sum(2)


def tstat(m):                                            # over months, last axis
    s = m.std(-1, ddof=1)
    return np.where(s > 0, m.mean(-1) / np.where(s > 0, s, 1) * np.sqrt(m.shape[-1]), 0.0)


def table(a, months):
    r = {}
    for f in FILT:
        for u in UNIV:
            x = cell(a, f, u, months)
            n = x[:, :, 0, 0].sum(1); nc = x[:, :, 1, 0].sum(1)
            R = x[:, :, 0, 1].sum(1) / np.maximum(n, 1); C = x[:, :, 1, 1].sum(1) / np.maximum(nc, 1)
            t = tstat(x[:, :, 0, 1])
            # against the control, month by month (the control scaled to the same number of trades)
            sc = np.where(x[:, :, 1, 0] > 0, x[:, :, 0, 0] / np.maximum(x[:, :, 1, 0], 1), 0)
            td = tstat(x[:, :, 0, 1] - x[:, :, 1, 1] * sc)
            w = x[:, :, 0, 3].sum(1) / np.maximum(n, 1)
            yr = np.stack([x[:, k:k + 12, 0, 1].sum(1) / np.maximum(x[:, k:k + 12, 0, 0].sum(1), 1)
                           for k in range(0, x.shape[1], 12)], 1)
            r[(f, u)] = dict(n=n, R=R, C=C, t=t, td=td, w=w, yr=yr)
    return r


if __name__ == '__main__' and len(sys.argv) == 2:
    for tf in (24, 4, 1):
        if not os.path.exists(f'{D}/alone{tf}.npy'):
            continue
        a, v = load(tf); T = table(a, CH); M = np.array([x[0] for x in v])
        minn = {24: 100, 4: 200, 1: 400}[tf]
        print(f'\n================ {tf}h bars, 2020-23 ================')
        for m in dict.fromkeys(M):
            rows = []; k = M == m
            for key, r in T.items():
                ok = k & (r['n'] >= minn)
                rows += [(r['t'][i], key, i) for i in np.flatnonzero(ok)]
            if not rows:
                continue
            rows.sort(key=lambda z: -z[0])
            r = T[('all', 'all coins')]; q = k & (r['n'] >= minn)
            print(f'--- {m}: {len(rows)} variants, {np.mean([z[0] > 0 for z in rows]):.0%} make money; '
                  f'average R {np.average(r["R"][q], weights=r["n"][q]):+.3f}, control {np.average(r["C"][q], weights=r["n"][q]):+.3f}')
            for t, key, i in rows[:4]:
                r = T[key]
                print(f'   {v[i][1]:26s} {v[i][2]:6s} {v[i][3]:12s} {key[0]:15s} {key[1]:9s} n={r["n"][i]:6.0f} R={r["R"][i]:+.3f} '
                      f't={t:+.1f} ctl={r["C"][i]:+.3f} t(diff)={r["td"][i]:+.1f} win={r["w"][i]:.0%}  '
                      + ' '.join(f'{y:+.2f}' for y in r['yr'][i]))
