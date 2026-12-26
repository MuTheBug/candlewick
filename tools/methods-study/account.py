# The fitted mix of all twelve methods as an account: at each bar's close take the best-scored signals
# (a score in the top `share` of the last 90 days' scores), one position per coin, a fixed number of
# slots, a fixed risk per trade, marked to market every bar. Yearly refits on the past only.
#   python3 account.py <mix dir with X> <state panel prefix (closes)> <hours per bar> <panel dir> <funding dir> [final]
import sys
from multiprocessing import Pool
import numba as nb
import numpy as np
import lightgbm as lgb

D, tf = sys.argv[1], int(sys.argv[3]); FINAL = sys.argv[-1] == 'final'; MR = 20
CUT = {1: 8784, 2: 17544, 3: 26304, 4: 35064, 5: 43848, 6: 52608, 7: 60624}
G = {}


@nb.njit(cache=True)
def account(px, coin, bar, side, score, entry, risk, exb, R, cut, slots, f, gross, t0, t1, bpd):
    """Signals sorted by bar, best score first. px [bar, coin]: closes. Returns the equity at each day's end and trades."""
    N = px.shape[1]; pos = np.full(N, -1, np.int64); q = 0; n = len(coin); eq = 1.0; cash = 1.0; out = np.ones((t1 - t0) // bpd + 1); amt = np.zeros(N); nt = 0; open_ = 0; sumr = 0.0
    while q < n and bar[q] < t0: q += 1
    for t in range(t0, t1):
        for c in range(N):                                         # exits done by this bar's close
            k = pos[c]
            if k >= 0 and exb[k] <= t: cash += amt[c] * R[k]; sumr += R[k]; pos[c] = -1; open_ -= 1
        eq = cash; g = 0.0
        for c in range(N):
            k = pos[c]
            if k >= 0: eq += amt[c] * side[k] * (px[t, c] - entry[k]) / risk[k]; g += amt[c] * entry[k] / risk[k]
        while q < n and bar[q] == t:                              # entries at the next open
            k = q; q += 1; c = coin[k]
            if score[k] < cut[t] or pos[c] >= 0 or open_ >= slots or eq <= 0: continue
            a = f * eq; v = a * entry[k] / risk[k]
            if g + v > gross * eq: continue
            pos[c] = k; amt[c] = a; open_ += 1; nt += 1; g += v
        if (t + 1) % bpd == 0: out[(t + 1 - t0) // bpd] = eq
    return out, nt, sumr


def fit(a):
    lab, yr = a; F, trig, y, ok, hour, cols, tr_ok = G['F'], G['trig'], G['y'], G['ok'], G['hour'], G['cols'][lab], G['keep'][lab]
    cut = CUT[yr]; tr = ok & tr_ok & (hour < cut - 45 * 24); te = (hour >= cut - 91 * 24) & (hour < CUT[yr + 1])
    P = dict(objective='regression', learning_rate=0.03, num_leaves=15, min_data_in_leaf=max(200, int(tr.sum() / 300)), feature_fraction=0.4, bagging_fraction=0.5, bagging_freq=1, lambda_l2=50.0,
             num_threads=1, verbose=-1, seed=7, deterministic=True, force_row_wise=True)
    X = np.column_stack([trig.astype(np.float32), F[:, cols]]); b = lgb.train(P, lgb.Dataset(X[tr], y[tr], categorical_feature=[0]), num_boost_round=200)
    p = np.full(len(y), -9.0); p[te] = b.predict(X[te]); p[~tr_ok] = -9.0; return lab, yr, p


def stats(x):
    eq = np.cumprod(1 + x); return eq[-1] ** (365 / len(x)) - 1, x.mean() / x.std(ddof=1) * 365 ** .5 if x.std() > 0 else 0.0, (eq / np.maximum(np.maximum.accumulate(eq), 1) - 1).min()


if __name__ == '__main__':
    z = np.load(f'{D}/mix{tf}.npz'); A = z['rank'] <= MR; trig, coin, hour, side, R, X, F = (z[k][A] for k in ('trig', 'coin', 'hour', 'side', 'R', 'X', 'F'))
    F = F.astype(np.float32); names, trigs = [str(x) for x in z['names']], [str(x) for x in z['trigs']]; y = np.nanmean(R[:, 1:3], 1); ok = np.isfinite(y); bpd = 24 // tf
    plain = [i for i, n in enumerate(names) if n.split('@')[0] in ('ema200_side', 'ema200_dist', 'momentum20', 'funding_3d', 'rel_volume', 'atr_pct', 'atr_ratio', 'range20', 'log_rank')]
    noflow = [i for i, n in enumerate(names) if not n.startswith(('flow_', 'delta_z'))]; flowt = np.array([t.startswith('Order flow') for t in trigs])
    G.update(F=F, trig=trig, y=y, ok=ok, hour=hour, cols={'all twelve': list(range(len(names))), 'without order flow': noflow, 'without the methods': plain},
             keep={'all twelve': np.ones(len(y), bool), 'without order flow': ~flowt[trig], 'without the methods': np.ones(len(y), bool)})
    YR = range(4, 7) if FINAL else range(1, 4); labs = list(G['cols'])
    with Pool(4) as p: res = p.map(fit, [(l, q) for l in labs for q in YR], chunksize=1)
    pz = np.load(sys.argv[2] + '_px.npz'); lp = np.cumsum(np.log1p(np.nan_to_num(pz['R'].astype(np.float64))), 0); N = lp.shape[1]          # closes rebuilt from returns, up to a constant per coin
    bar = hour // tf - 1; ref = np.exp(lp); base = np.full(N, np.nan)
    import bars
    PX = bars.open_panel(sys.argv[4]); C = PX['c']; cl = np.asarray(C[tf - 1::tf], dtype=np.float64)[:lp.shape[0]]; cl = np.where(np.isfinite(cl), cl, np.nan)
    for c in np.unique(coin):                                       # fill gaps with the last close
        v = cl[:, c]; i = np.maximum.accumulate(np.where(np.isfinite(v), np.arange(len(v)), 0)); cl[:, c] = v[i]
    cl = np.nan_to_num(cl, nan=1.0); EX = ('own', '2R', 'trail', 'exit')
    for l in labs:
        p = np.full(len(y), -9.0); prev90 = {}
        for lab, yr, q in res:
            if lab == l: k = hour >= CUT[yr]; p = np.where(k & (q > -9), q, p); prev90[yr] = q
        for share, slots, f in ((0.05, 5, .01), (0.1, 5, .01), (0.1, 10, .01), (0.2, 10, .01)):
            T = cl.shape[0]; cut = np.full(T, 9.0)
            for yr in YR:
                q = prev90[yr]; k = np.flatnonzero(q > -9); b = bar[k]; s = q[k]; o = np.argsort(b, kind='stable'); b, s = b[o], s[o]
                for d in range(CUT[yr] // tf, CUT[yr + 1] // tf, bpd):
                    i0, i1 = np.searchsorted(b, d - 90 * bpd), np.searchsorted(b, d)
                    if i1 - i0 > 100: cut[d:d + bpd] = np.quantile(s[i0:i1], 1 - share)
            t0, t1 = CUT[YR[0]] // tf, CUT[YR[-1] + 1] // tf; line = []
            for e in (1, 0, 3):
                g = np.isfinite(R[:, e]) & (p > -9); o = np.flatnonzero(g); o = o[np.lexsort((-p[o], bar[o]))]
                eq, nt, sr = account(cl, coin[o].astype(np.int64), bar[o].astype(np.int64), side[o].astype(np.float64), p[o], X[o, 4], X[o, 5], (X[o, e] // tf - 1).astype(np.int64), R[o, e].astype(np.float64), cut, slots, f, 5.0, t0, t1, bpd)
                x = eq[1:] / eq[:-1] - 1; s = stats(x); ys = [stats(x[(CUT[q] - CUT[YR[0]]) // 24:(CUT[q + 1] - CUT[YR[0]]) // 24])[1] for q in YR]
                line.append(f'{EX[e]}: {nt} trades {sr / max(nt, 1):+.3f}R {s[0]:+.0%}/yr Sharpe {s[1]:+.2f} worst {s[2]:.0%} ({" ".join(f"{v:+.1f}" for v in ys)})')
                if e == 1: np.save(f'{D}/acct{tf}_{l.replace(" ", "")}_{share}_{slots}{"_final" if FINAL else ""}.npy', x)
            print(f'{tf}h {l:20s} best {share:3.0%}, {slots:2d} slots, risk 1%: ' + ' | '.join(line), flush=True)
