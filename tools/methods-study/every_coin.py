# The Auto Trader's default since 0.21.0: the Gann HiLo turn with the Ichimoku cloud (4h) on each of the
# most traded coins, nothing picked, as an account under the app's own risk rules: a share of the balance
# risked at each stop, caps on the open risk in all and on one side, no new trades for the day after the
# daily loss limit, risk halved and quartered in a drawdown (at the last step the trader stops; here you
# reset it at once and the stops are counted). One trade at a time per coin. The coins of a day are the
# biggest by the turnover of the 30 days before that are listed 14+ days, as the app takes them.
#   python3 every_coin.py <panel dir> <funding dir> <trend_trades prefix, 4h> [scan_app's output files]
# With scan_app's files the 3 pairs the app's scan picks each month go through the same account.
import json, sys
import numba as nb
import numpy as np

picks_files = sys.argv[4:]; sys.argv = ['rules.py', sys.argv[1], sys.argv[2], sys.argv[3], '4']
import rules, bars  # noqa: E402

rule, coin, mon, d, R, rank = rules.load()
X = np.fromfile(sys.argv[3] + '.bin', dtype=np.float32).reshape(-1, 9); e, x, stop = X[:, 3].astype(np.int64), X[:, 4].astype(np.int64), X[:, 7].astype(float)
TK, HI = rule == 0, rule == 2; P = rules.P; T = 60624; SY = {s: j for j, s in enumerate(P['syms'])}
raw = np.asarray(P['c'], dtype=np.float64); C = raw.copy(); O = np.asarray(P['o'], dtype=np.float64)
for j in range(C.shape[1]):                                        # gaps: the last price
    ok = np.isfinite(C[:, j]); i = np.maximum.accumulate(np.where(ok, np.arange(T), 0)); C[:, j] = C[i, j]
Pe = O[np.minimum(e, T - 1), coin]; Pe = np.where(np.isfinite(Pe), Pe, C[np.maximum(e - 1, 0), coin])
first = np.array([np.argmax(np.isfinite(raw[:, j])) if np.isfinite(raw[:, j]).any() else 10 ** 9 for j in range(C.shape[1])])
least = np.where(coin == SY['BTCUSDT'], .001 * Pe, np.where(coin == SY['ETHUSDT'], .01 * Pe, 5.0))      # Bybit's smallest orders, USDT


def ranks(by, days=14, out=()):
    """Place of every coin on every day among those listed `days`+ days, 1 = the biggest by `by` (days x coins)."""
    D = T // 24; r = np.full((D + 1, C.shape[1]), 9999, np.int64)
    for k in range(1, D + 1):
        ok = np.isfinite(raw[k * 24 - 1]) & ((k * 24 - first) / 24 >= days); ok[list(out)] = False
        o = np.argsort(np.where(ok, by[k], np.inf), kind='stable')[:ok.sum()]; r[k, o] = np.arange(1, len(o) + 1)
    return r[np.minimum(np.maximum(e - 1, 0) // 24, D), coin]


@nb.njit(cache=True)
def account(e, x, coin, d, stop, R, Pe, risk, least, C, bal, cap, side, loss, posmax, dd1, dd2, dd3, t0, t1):
    """Trades sorted by entry hour, each with its own risk. Balance at the end of each day (start 1), trades taken, sum of R, stops of the trader, trades open on average, too small."""
    n = len(e); q = 0; held = np.full(C.shape[1], -1, np.int64); amt = np.zeros(n); cash = 1.0; eq = 1.0; hwm = 1.0; out = np.ones((t1 - t0) // 24 + 1); start = 1.0; halted = False
    took = 0; tot = 0.0; resets = 0; opensum = 0.0; steps = 0; small = 0
    while q < n and e[q] < t0: q += 1
    for t in range(t0, t1, 4):
        openr = 0.0; one = np.zeros(2); eq = cash; op = 0
        for c in range(C.shape[1]):
            k = held[c]
            if k < 0: continue
            if x[k] <= t: cash += amt[k] * R[k]; eq += amt[k] * R[k]; held[c] = -1; continue
            eq += amt[k] * d[k] * (C[max(t - 1, 0), c] - Pe[k]) / (Pe[k] * stop[k]); openr += amt[k]; one[0 if d[k] > 0 else 1] += amt[k]; op += 1
        opensum += op; steps += 1
        if t % 24 == 0: out[(t - t0) // 24] = eq; start = eq; halted = False
        if eq <= start * (1 - loss): halted = True
        hwm = max(hwm, eq); dd = 1 - eq / hwm
        if dd >= dd3: resets += 1; hwm = eq; dd = 0.0
        s = 0.25 if dd >= dd2 else 0.5 if dd >= dd1 else 1.0
        while q < n and e[q] < t: q += 1
        while q < n and e[q] < t + 4:
            k = q; q += 1; c = coin[k]
            if held[c] >= 0 or halted or eq <= 0: continue
            z = 0 if d[k] > 0 else 1; room = min(cap - openr / eq, side - one[z] / eq)
            if room <= .0001: continue
            r = min(risk[k] * s, room, posmax * stop[k])
            if bal > 0 and r * eq * bal / stop[k] < least[k]: small += 1; continue
            held[c] = k; amt[k] = r * eq; openr += amt[k]; one[z] += amt[k]; took += 1; tot += R[k]
    out[-1] = eq; return out, took, tot, resets, opensum / steps, small


hour = lambda m: int((np.datetime64('2020-01') + np.timedelta64(m, 'M')).astype('datetime64[h]').astype(np.int64) - np.datetime64('2020-01', 'h').astype(np.int64))
CAPS = dict(cap=.03, side=.02, loss=.03, posmax=2.0, dd=(.05, .10, .20)); WIN = ((0, 48), (24, 48), (48, 83))


def runs(t, risk, n=40, seed=1, bal=0, windows=WIN, cap=.03, side=.02, loss=.03, posmax=2.0, dd=(.05, .10, .20)):
    """Every window with n random orders of the signals of one bar (n = 0: the biggest coin first). t: the trades' columns."""
    rng = np.random.default_rng(seed); out = []
    for a, z in windows:
        g = []
        for q in range(max(1, n)):
            i = np.lexsort((rng.random(len(t[0])) if n else t[8], t[0]))
            eq, took, tot, rs, av, sm = account(*(v[i] for v in t[:7]), np.full(len(i), risk) if np.isscalar(risk) else risk[i], t[7][i], C, bal, cap, side, loss, posmax, *dd, hour(a), min(hour(z), T))
            r = eq[1:] / eq[:-1] - 1; yr = len(r) / 365
            g.append((eq[-1] ** (1 / yr) - 1, r.mean() / r.std() * 365 ** .5, (eq / np.maximum.accumulate(eq) - 1).min(), took / yr, tot / max(took, 1), av, rs, sm / max(took + sm, 1), eq, r.min()))
        out.append(g)
    return out


def trades(k, place):
    i = np.flatnonzero(k); return tuple(v[i] for v in (e, x, coin, d.astype(float), stop, R, Pe, least, place))


def show(lab, o, spread=False):
    L = f'{lab:58s}'
    for g in o:
        m = np.median(np.array([q[:8] for q in g], float), 0); s = np.array([q[1] for q in g]); y = np.array([q[0] for q in g])
        L += f' | {m[0]:+5.0%} {m[1]:5.2f} {m[2]:4.0%} {m[3]:4.0f} {m[4]:+.3f}R {m[5]:3.1f}' + (f' ({np.percentile(s, 10):.2f}..{np.percentile(s, 90):.2f}, {np.percentile(y, 10):+.0%}..{np.percentile(y, 90):+.0%})' if spread and len(g) > 1 else '') + (f' stops {m[6]:.0f}' if m[6] >= 1 else '')
    print(L, flush=True)


def picked(files, only=True, risk=None):
    """The pairs of the app's scan (scan_app), each month's trades at the risk the app gives each."""
    row = []; key = {(int(rule[i]), int(coin[i]), int(e[i]), int(d[i])): i for i in np.flatnonzero(TK | HI)}
    for q in (json.loads(l) for f in files for l in open(f, encoding='utf-8')):
        if q['rules'] != 'cloud' or 'symbol' not in q or (only and not q['picked']): continue
        c = SY[q['symbol']]; step = 4 if q['tf'] == '4h' else 24
        for et, r, lg, xt, pe, st in q['trades']:
            h = (et - bars.T0) // 3600; i = key.get((0 if q['name'].startswith('Ichimoku') else 2, c, h, 1 if lg else -1)) if step == 4 else None
            row.append((h, x[i] if i is not None else min((xt - bars.T0) // 3600 + step, T - 1), c, 1. if lg else -1., abs(st / pe - 1), min(10, max(-3, r)), pe, 5., 0., risk or q['risk'] / 100))
    w = np.array(row, float); return tuple(w[:, k].astype(np.int64) if k < 3 else w[:, k] for k in range(9)), w[:, 9]


if __name__ == '__main__':
    VOL = np.asarray(P['rank'], dtype=float); r14 = ranks(VOL); U = r14 <= 20; H = trades(HI & U, r14)
    print('growth a year, Sharpe ratio, worst fall, trades a year, R a trade, trades open on average; 2020-23 | 2022-23 | 2024-26\nmedian of 40 random orders of the signals of one bar (10%..90%)')
    print('== the app: 20 coins, 1% of the balance at risk a trade, at most 3% in all and 2% a side'); base = runs(H, .01); show('Gann HiLo with the cloud', base, True); show('  the biggest coin first', runs(H, .01, 0))
    if picks_files:
        print("== the 3 pairs the app's own scan picks each month out of the two cloud rules (2022-23 | 2024-26)")
        for lab, a in (('at the risk the app gives them (quarter Kelly, at most 1%)', {}), ('at 1% each', {'risk': .01})): t, f = picked(picks_files, **a); show(lab, runs(t, f, 0, windows=WIN[1:]))
        t, f = picked(picks_files, only=False); show('every pair that passes', runs(t, f, 0, windows=WIN[1:]))
    print('== by year, one line per rule (each year on its own)')
    yr = tuple((12 * y, min(12 * y + 12, 83)) for y in range(7))
    for lab, k in (('Gann HiLo with the cloud', HI & U), ('Ichimoku TK cross with the cloud', TK & U)):
        o = runs(trades(k, r14), .01, windows=yr); print(f'{lab:58s} ' + ' '.join(f'{2020 + y}: {np.median([q[8][-1] - 1 for q in g]):+.0%}' for y, g in enumerate(o)))
    g = base[2]; m = [np.concatenate([[1], q[8][np.minimum(np.arange(1, 36) * 365 // 12, len(q[8]) - 1)]]) for q in g]; print('2024-26: months up', f'{np.mean([(np.diff(v) > 0).mean() for v in m]):.0%}', 'days up', f'{np.mean([((q[8][1:] > q[8][:-1]).mean()) for q in g]):.0%}', 'worst day', f'{np.median([q[9] for q in g]):.1%}')
    print('== risk a trade (the same caps)')
    for f in (.0025, .005, .0075, .01, .015, .02): show(f'  {f:.2%}', runs(H, f))
    print('== the modes of the Risk setup')
    for lab, f, c in (('Conservative: 0.3%, caps 1.5% / 1%', .003, dict(cap=.015, side=.01, loss=.02, posmax=1., dd=(.03, .06, .10))), ('Balanced: 0.75%, 3% / 2%', .0075, dict(cap=.03, side=.02, loss=.04, posmax=2., dd=(.05, .10, .20))),
                      ('Aggressive: 2%, 8% / 5%', .02, dict(cap=.08, side=.05, loss=.10, posmax=5., dd=(.10, .20, .35))), ('Gambler: 8%, 40% / 25%', .08, dict(cap=.40, side=.25, loss=.35, posmax=20., dd=(.25, .45, .70)))): show('  ' + lab, runs(H, f, **c))
    print('== a balance of 200 USDT: BTC and ETH left out (their smallest orders are too big), 5 USDT the smallest order')
    be = (SY['BTCUSDT'], SY['ETHUSDT']); r2 = ranks(VOL, out=be); k = HI & (r2 <= 20); t2 = trades(k, r2); o = runs(t2, .01, bal=200); show('  the next two coins instead', o, True); print('    too small to place:', f'{np.median([q[7] for q in o[2]]):.1%} of the trades of 2024-26')
    show('  the same, any order size', runs(t2, .01))
    print('== how many coins')
    for lab, z in (('HiLo', HI), ('TK cross', TK)):
        for N in (3, 5, 10, 15, 20, 25, 30, 40, 50, 100): k = z & (r14 <= N); show(f'  {lab}, {N} coins', runs(trades(k, r14), .01, 20))
    print('== other ways to choose the 20 coins, other rules')
    qv = np.nan_to_num(np.asarray(P['qv'], dtype=np.float64)); D = T // 24; day = np.vstack([np.zeros((1, C.shape[1])), qv[:D * 24].reshape(D, 24, -1).sum(1)])
    r24 = ranks(-day); r50, r200 = ranks(VOL, 50), ranks(VOL, 200)
    for lab, k, pl in (('HiLo, by the turnover of 24 hours', HI & (r24 <= 20), r24), ('HiLo, listed 50+ days', HI & (r50 <= 20), r50), ('HiLo, listed 200+ days', HI & (r200 <= 20), r200), ('TK cross', TK & U, r14),
                       ('each coin trades both, whichever fires first', (HI | TK) & U, r14), ('half the coins each', U & ((HI & (coin % 2 == 0)) | (TK & (coin % 2 == 1))), r14), ('  the other halves', U & ((HI & (coin % 2 == 1)) | (TK & (coin % 2 == 0))), r14)): show('  ' + lab, runs(trades(k, pl), .01))
    print('== costs higher by, of the position')
    for c in (.0005, .001, .002): t = list(H); t[5] = np.clip(H[5] - c / H[4], -3, 10); show(f'  {c:.2%}', runs(tuple(t), .01))
    q = R[HI & U]; w = np.bincount(coin[HI & U & (mon >= 48)], R[HI & U & (mon >= 48)], C.shape[1]); top = np.argsort(-w)[:10]; print('== without the 10 best coins of 2024-26:', ' '.join(P['syms'][j] for j in top)); k = HI & U & ~np.isin(coin, top); show('  (known only afterwards)', runs(trades(k, r14), .01))
    s, h = stop[HI & U], (x - e)[HI & U]; print(f'== the trades: stop {np.median(s):.1%} away (10%: {np.percentile(s, 10):.1%}, 90%: {np.percentile(s, 90):.1%}), held {np.median(h):.0f} hours ({h.mean():.0f} on average), {(q > 0).mean():.0%} win, {q[q > 0].mean():+.2f}R a win, {q[q <= 0].mean():+.2f}R a loss')
