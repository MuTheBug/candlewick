# The choices of frozen.json on 2024-01..2026-11, next to what they did on 2020-23.
#   python3 final.py signals <dir of alone*.npy> <dir of the state panels, pairs and trend_trades files>
#   python3 final.py books <echo data dir> <book readings prefix> <panel dir> <systems.npz>
import json, os, sys
import numpy as np

Z = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'frozen.json')))
MODE, ARG = sys.argv[1], sys.argv[2:]


def signals(alone, D):
    import analyse_alone as aa; aa.D = alone
    import filters
    from pairs import sharpe
    print('== each method alone: 2020-23 (chosen on it) -> 2024-26'); sums = {}
    for tf in (24, 4, 1):
        a, v = aa.load(tf); T = aa.table(a, aa.TE)
        for x in [q for q in Z['alone'] if q['tf'] == tf]:
            r = T[(x['filter'], x['coins'])]; q = x['variant']; assert v[q] == x['name']; y = r['yr'][q]; sums.setdefault(tf, []).append(r['R'][q])
            print(f'{tf:2d}h {" / ".join(x["name"]):58s} {x["filter"]:14s} {x["coins"]:9s} {x["R"]:+.3f}R t {x["t"]:+.1f}  ->  n={r["n"][q]:6.0f} R={r["R"][q]:+.3f} t={r["t"][q]:+.1f}  control {r["C"][q]:+.3f} (t against it {r["td"][q]:+.1f})  by year ' + ' '.join(f'{k:+.2f}' for k in y))
    for tf, s in sums.items(): print(f'{tf}h: {np.sum(np.array(s) > 0)} of {len(s)} still make money, average {np.mean(s):+.3f}R')
    print('\n== filters on the app\'s 55 trend rules (4h, top 20)')
    T = filters.load(f'{D}/tt4', 4, f'{D}/st4', f'{D}/st24', 20)
    for lab, A, n0 in (('2020-23', T['hour'] < 35064, 48), ('2024-26', T['hour'] >= 35064, 35)):
        R, S, m = T['R'][A], T['S'][A], T['mon'][A] - (0 if n0 == 48 else 48); g = m < n0; R, S, m = R[g], S[g], m[g]
        def row(k): n, r, t = filters.mt(R[k], m[k], n0); return f'{r:+.3f} (t {t:+.1f}, n={n})'
        print(f'{lab}: no filter {row(slice(None))}')
        for f in Z['filters_4h_trend_rules']:
            s = S[:, T['names'].index(f)]; k = s > 0; ca, co = np.bincount(m[k], minlength=n0), np.bincount(m[s < 0], minlength=n0); q = (ca > 20) & (co > 20)
            d = np.bincount(m[k], R[k], n0)[q] / ca[q] - np.bincount(m[s < 0], R[s < 0], n0)[q] / co[q]
            print(f'   {f:20s} agrees {row(k)}  disagrees {row(s < 0)}  t of the gap {d.mean() / d.std(ddof=1) * len(d) ** .5:+.1f}   agrees by year ' + ' '.join(f'{R[k & (m // 12 == y)].mean():+.2f}' for y in range(-(-n0 // 12))))
    T = filters.load(f'{D}/tt24', 24, f'{D}/st24', f'{D}/st24', 20); A = (T['hour'] >= 35064) & (T['mon'] < 83); n, r, t = filters.mt(T['R'][A], T['mon'][A] - 48, 35); print(f'daily trend rules 2024-26, no filter: {r:+.3f}R (t {t:+.1f}, n={n})')
    print('\n== pairs of methods held together (top 20): the 10 best of 2020-23')
    for f in ('pairs4_20', 'pairs24_20'):
        z = np.load(f'{D}/{f}.npz'); p = z['pnl'].astype(np.float64); s0, s1 = sharpe(p[:, 93:1461]), sharpe(p[:, 1461:2526]); nm = [str(x) for x in z['names']]; g = z['pi'] != z['pj']
        k = [int(np.flatnonzero((z['pi'] == nm.index(x['pair'][0])) & (z['pj'] == nm.index(x['pair'][1])))[0]) for x in Z['pairs'] if x['set'] == f]
        rk = np.argsort(np.argsort(s0[g])), np.argsort(np.argsort(s1[g]))
        print(f'{f}: the 10 best had Sharpe {s0[k].mean():+.2f} -> {s1[k].mean():+.2f}; all pairs {s0[g].mean():+.2f} -> {s1[g].mean():+.2f}; rank correlation of the two periods {np.corrcoef(*rk)[0, 1]:+.2f}')
        for q in k: print(f'   {nm[z["pi"][q]]:20s} & {nm[z["pj"][q]]:24s} {s0[q]:+.2f} -> {s1[q]:+.2f}')


def books(data, prefix, panel, sysf):
    from book import Book, stats
    from books import GROUP, group_score, load
    from flow import daily, ema
    from flow2 import echo, ranks, raw, run, sides, unit
    from systems import scaled
    B, a, names, j = load(data, prefix, panel); P = (B.days('2020-04-03', '2023-12-31'), B.days('2024-01-01', '2026-11-30')); Y = [B.days(f'{y}-01-01', f'{y}-12-31' if y < 2026 else '2026-11-30') for y in (2024, 2025, 2026)]
    one = lambda s: f'{s[0]:+5.0%}/yr Sharpe {s[1]:+.2f} worst {s[2]:4.0%}'
    def show(lab, x): print(f'{lab:52s} {one(stats(x[P[0]]))}  ->  {one(stats(x[P[1]]))}   by year ' + ' '.join(f'{stats(x[q])[1]:+.2f}' for q in Y))
    ec = B.run(B.trend); print('== Echo with a method added at +50% (2020-23 -> 2024-26)'); show('Echo', ec)
    m = B.elig[:1461]; size = lambda S: S * np.abs(B.trend[:1461][m]).mean() / max(np.abs(S[:1461][m]).mean(), 1e-12)
    for ks in Z['echo_plus_50']:
        if ks == ['ALL TWELVE']:
            S = 0.0
            for g in GROUP: s = group_score(a, names, j, g); S = S + s / np.abs(s[:1461][m]).mean()
        else: S = sum(size(np.asarray(a[:, j, names.index(k)], dtype=np.float64)) for k in ks)
        show('  + ' + (ks[0] if len(ks) == 1 else 'the average of these four'), B.run(B.trend + 0.5 * size(S)))
    print('\n== the order-flow book (coin against coin)')
    V, TB, _ = daily(panel, B); on = V > 0; r = np.where(on, (2 * TB - V) / np.where(on, V, 1), 0.0); e = {n: ranks(B, ema(r, n, on)) for n in (10, 20, 30)}; mix = sum(e.values()) / 3; sm = (3, 5, 8)
    late = np.vstack([np.full((1, mix.shape[1]), np.nan), mix[:-1]]); W = {}
    for lab, S, k, f in (('MAIN: 10/20/30 days, 20% a side', mix, 3, .2), ('20 days, 20% a side', e[20], 3, .2), ('10/20/30, 15 a side', mix, 15, 0), ('10/20/30, 10 a side', mix, 10, 0), ('10/20/30, 8 a side', mix, 8, 0), ('10/20/30, 10 a side, data a day late', late, 10, 0)):
        W[lab] = raw(B, sides(B, S, k, f), sm, 0); x = run(B, W[lab])[0]; show(lab, x)
        if k == 3 and S is mix: print(f'{"":52s} correlation with Echo {np.corrcoef(x[P[0]], ec[P[0]])[0, 1]:+.2f} -> {np.corrcoef(x[P[1]], ec[P[1]])[0, 1]:+.2f}')
    print('\n== Echo and the order-flow book in one account, same volatility target'); E = unit(B, echo(B)); show('Echo through the same steps', run(B, E, cap=1e9)[0]); both = None
    for lab in W:
        x = run(B, E + unit(B, W[lab]), cap=1e9)[0]; show(f'Echo + {lab}', x); both = x if both is None else both
    show('Echo + half as much of the main flow book', run(B, E + 0.5 * unit(B, W['MAIN: 10/20/30 days, 20% a side']), cap=1e9)[0])
    cl = size(np.asarray(a[:, j, names.index('ichi_cloud|24h|medium')], dtype=np.float64)); Ec = unit(B, raw(B, np.where(B.elig, (B.trend + 0.5 * cl) * B.iv, 0.0), sm, 8))
    show('Echo with the cloud + flow', run(B, Ec + unit(B, W['MAIN: 10/20/30 days, 20% a side']), cap=1e9)[0])
    print('\n== signal systems as accounts'); z = np.load(sysf); nm = [str(x) for x in z['names']]; mo = ((np.datetime64('2020-01-01') + np.arange(z['pnl'].shape[1])).astype('datetime64[M]') - np.datetime64('2020-01', 'M')).astype(int); Rk = []
    for k, n in enumerate(nm):
        x = scaled(z['pnl'][k], g=z['gross'][k], gross=3.0); Rk.append(x); s = np.bincount(mo, z['pnl'][k])[48:83]; show(f'{n} (t {s.mean() / s.std(ddof=1) * 35 ** .5:+.1f})', x)
    def vt(x, tv=0.8, lb=30):
        o = np.zeros_like(x); s = 0.0
        for t in range(len(x)):
            o[t] = x[t] * s; w = x[max(0, t - lb + 1):t + 1]; q = w.std(ddof=1) * 365 ** .5 if len(w) >= 15 else 0.0; s = min(3.0, tv / q) if q > 0 else 0.0
        return o
    al = vt(np.mean(Rk, 0)); show('ALL 18, equal money', al); show('Echo + ALL 18', vt((ec + al) / 2)); show('Echo + flow + ALL 18', vt((2 * both + al) / 3))


{'signals': signals, 'books': books}[MODE](*ARG)
