# Walk-forward test of the tuning loop itself (docs/tuning-study.md).
#
#   python3 -I walkforward.py <dir with lib24.npy lib4.npy lib1.npy and their .names.txt>
#
# Every month m it looks only at months up to m-2 (a month's gap, so no trade still open is
# read), picks strategies by how they did, and trades them in month m. Only those months
# count. The procedures (fixed before any result was seen):
#   bars:    daily, 4h, 1h, or all three as one pool
#   unit:    global      a strategy on every coin
#            global_side a strategy's longs or shorts on every coin
#            pair        a strategy on one coin (as the Auto Trader picks)
#            coinbest    each coin's single best strategy
#            scan        as the Auto Trader's scan: each coin's best on a development window that
#                        also made money on the holdout after it (the last fifth of the window)
#   score:   meanR (R a trade), tTrade (t over trades), tMonth (t over months; global units)
#   lookback 6, 12, 24 or 36 months (fewer at the start, at least 12)
#   pick:    global units: the best 1, 3 or 10; pairs: the best 10, 50 or 200;
#            coinbest: its best if the score is above 0, or above t = 2; scan: all coins that
#            pass, or the best 3 or 20
# Stage A (choosing the procedure): the walk-forward months 2022-01..2023-12.
# Stage B (the test, read once): the walk-forward months 2024-01..2026-11, for the procedure
# with the best stage A t, the best 5, and all of them.
# The 4-unit Turtle strategy (backtest only) is left out.
import itertools, math, os, sys
import numpy as np

D = sys.argv[1]
A_MONTHS = range(24, 48)
B_MONTHS = range(48, 83)
GAP = 1


def load(tf):
    a = np.load(os.path.join(D, f'lib{tf}.npy'), mmap_mode='r')
    names = [l.rstrip('\n').split('\t') for l in open(os.path.join(D, f'lib{tf}.names.txt'))]
    keep = [i for i, (nm, units) in enumerate(names) if int(units) == 1]
    a = np.asarray(a[keep], dtype=np.float64)
    return a, [f'{tf}h {names[i][0]}' for i in keep]


def tstat(x):
    x = np.asarray(x, dtype=float)
    if len(x) < 3 or x.std(ddof=1) == 0:
        return 0.0
    return float(x.mean() / x.std(ddof=1) * math.sqrt(len(x)))


def scores(n, r, r2, kind):
    """n, r, r2: window sums. Returns the score (-inf where too few trades is handled outside)."""
    with np.errstate(divide='ignore', invalid='ignore'):
        mean = r / n
        if kind == 'meanR':
            return mean
        var = r2 / n - mean ** 2
        return mean / np.sqrt(np.maximum(var, 1e-9)) * np.sqrt(n)


def prepare(cells):
    """cells: (S, N, M, 6) -> the fields, their running sums over months, and their sums over coins."""
    n, r, r2, nl, rl = (cells[..., k] for k in range(5))
    cum = [np.concatenate([np.zeros(x.shape[:-1] + (1,)), np.cumsum(x, axis=-1)], axis=-1) for x in (n, r, r2, nl, rl)]
    glob = [x.sum(axis=1) for x in (n, r, r2, nl, rl)]  # (S, M)
    return (n, r, r2, nl, rl), cum, glob


def run(prep, unit, score, look, pick):
    """Returns per walk-forward month (trades, sumR, sumR2, longs sumR, shorts sumR)."""
    (n, r, r2, nl, rl), (cn, cr, cr2, cnl, crl), (gn, gr, gr2, gnl, grl) = prep
    S, N, M = n.shape
    out = {}
    for m in list(A_MONTHS) + list(B_MONTHS):
        hi = m - GAP  # window months [lo, hi)
        lo = max(0, hi - look)
        if hi - lo < min(12, look):
            continue
        if unit == 'global':
            wn, wr, wr2 = (c[:, :, hi].sum(1) - c[:, :, lo].sum(1) for c in (cn, cr, cr2))
            if score == 'tMonth':
                sc = np.array([tstat(gr[s, lo:hi]) for s in range(S)])
            else:
                sc = scores(wn, wr, wr2, score)
            sc = np.where(wn >= 30, sc, -np.inf)
            sel = [s for s in np.argsort(-sc)[:pick] if np.isfinite(sc[s])]
            tn = sum(gn[s, m] for s in sel); tr = sum(gr[s, m] for s in sel); tr2 = sum(gr2[s, m] for s in sel)
            tl = sum(grl[s, m] for s in sel); ts = tr - tl
        elif unit == 'global_side':
            # Longs and shorts as separate units; R^2 split by trade count (not stored per side).
            wn, wr, wr2, wnl, wrl = (c[:, :, hi].sum(1) - c[:, :, lo].sum(1) for c in (cn, cr, cr2, cnl, crl))
            un = np.concatenate([wnl, wn - wnl]); ur = np.concatenate([wrl, wr - wrl])
            ur2 = np.concatenate([wr2 * wnl / np.maximum(wn, 1), wr2 * (wn - wnl) / np.maximum(wn, 1)])
            if score == 'tMonth':
                sc = np.array([tstat(grl[s, lo:hi]) for s in range(S)] + [tstat(gr[s, lo:hi] - grl[s, lo:hi]) for s in range(S)])
            else:
                sc = scores(un, ur, ur2, score)
            sc = np.where(un >= 30, sc, -np.inf)
            sel = [u for u in np.argsort(-sc)[:pick] if np.isfinite(sc[u])]
            tn = tr = tr2 = tl = ts = 0.0
            for u in sel:
                s = u % S
                if u < S:
                    tn += gnl[s, m]; tr += grl[s, m]; tl += grl[s, m]
                else:
                    tn += gn[s, m] - gnl[s, m]; tr += gr[s, m] - grl[s, m]; ts += gr[s, m] - grl[s, m]
                tr2 += gr2[s, m] * 0.5
        elif unit == 'scan':
            # As the Auto Trader's scan: each coin's best strategy on the development window
            # (the `look` months before the holdout), kept only if it also made money on the
            # holdout (the last fifth of the window); `pick` = how many coins at most (0 = all).
            ho = max(1, look // 5)
            dlo, dhi = lo, hi - ho
            wn, wr, wr2 = (c[:, :, dhi] - c[:, :, dlo] for c in (cn, cr, cr2))
            sc = scores(wn, wr, wr2, score)
            sc = np.where(wn >= 10, sc, -np.inf)
            best = np.argmax(sc, axis=0)
            bs = sc[best, np.arange(N)]
            hn = cn[best, np.arange(N), hi] - cn[best, np.arange(N), dhi]
            hr = cr[best, np.arange(N), hi] - cr[best, np.arange(N), dhi]
            ok = np.isfinite(bs) & (bs > 0) & (hn >= 3) & (hr > 0)
            jj = np.arange(N)[ok]
            if pick:
                jj = jj[np.argsort(-bs[jj])[:pick]]
            ss = best[jj]
            tn = n[ss, jj, m].sum(); tr = r[ss, jj, m].sum(); tr2 = r2[ss, jj, m].sum()
            tl = rl[ss, jj, m].sum(); ts = tr - tl
        else:
            wn, wr, wr2 = (c[:, :, hi] - c[:, :, lo] for c in (cn, cr, cr2))  # (S, N)
            sc = scores(wn, wr, wr2, 'tTrade' if score == 'tMonth' else score)
            sc = np.where(wn >= 10, sc, -np.inf)
            if unit == 'pair':
                flat = sc.ravel()
                k = min(pick, flat.size)
                idx = np.argpartition(-flat, k - 1)[:k]
                idx = idx[np.isfinite(flat[idx])]
                ss, jj = np.unravel_index(idx, sc.shape)
            else:  # coinbest
                best = np.argmax(sc, axis=0)
                bs = sc[best, np.arange(N)]
                ok = bs > (0 if pick == 0 else 2.0)
                jj = np.arange(N)[ok]
                ss = best[ok]
            tn = n[ss, jj, m].sum(); tr = r[ss, jj, m].sum(); tr2 = r2[ss, jj, m].sum()
            tl = rl[ss, jj, m].sum(); ts = tr - tl
        out[m] = (float(tn), float(tr), float(tr2), float(tl), float(ts))
    return out


def summary(res, months):
    ms = [m for m in months if m in res]
    if not ms:
        return dict(n=0, R=0.0, t=0.0, sharpe=0.0, pos=0.0, perMonth=0.0, longR=0.0, shortR=0.0)
    tn = sum(res[m][0] for m in ms); tr = sum(res[m][1] for m in ms)
    monthly = [res[m][1] for m in ms]
    sd = np.std(monthly, ddof=1) if len(ms) > 2 else 0
    return dict(n=tn, R=tr / tn if tn else 0.0, t=tstat(monthly), sharpe=float(np.mean(monthly) / sd * math.sqrt(12)) if sd > 0 else 0.0,
                pos=float(np.mean([x > 0 for x in monthly])), perMonth=tn / len(ms),
                longR=sum(res[m][3] for m in ms), shortR=sum(res[m][4] for m in ms))


def fmt(s):
    return (f"trades {s['n']:7.0f} ({s['perMonth']:6.0f}/mo) R/trade {s['R']:+.3f} monthly t {s['t']:+.2f} "
            f"Sharpe {s['sharpe']:+.2f} months up {s['pos']:.0%} (R from longs {s['longR']:+.0f}, shorts {s['shortR']:+.0f})")


if __name__ == '__main__':
    data = {}
    for tf in ('24', '4', '1'):
        if os.path.exists(os.path.join(D, f'lib{tf}.npy')):
            data[tf] = load(tf)
    if len(data) == 3:
        data['all'] = (np.concatenate([data[t][0] for t in ('24', '4', '1')]), sum((data[t][1] for t in ('24', '4', '1')), []))
    procs = []
    for tf in data:
        for unit, scs, picks in (('global', ('meanR', 'tTrade', 'tMonth'), (1, 3, 10)),
                                 ('global_side', ('meanR', 'tTrade', 'tMonth'), (1, 3, 10)),
                                 ('pair', ('meanR', 'tTrade'), (10, 50, 200)),
                                 ('coinbest', ('meanR', 'tTrade'), (0, 2)),
                                 ('scan', ('meanR', 'tTrade'), (0, 3, 20))):
            for sc, look, pk in itertools.product(scs, (6, 12, 24, 36), picks):
                procs.append((tf, unit, sc, look, pk))
    print(f"{len(procs)} procedures")
    rows = []
    for tf in data:
        prep = prepare(data[tf][0])
        for p in procs:
            if p[0] == tf:
                res = run(prep, *p[1:])
                rows.append((p, summary(res, A_MONTHS), summary(res, B_MONTHS)))
        del prep
    # Baselines: every strategy on every coin, no choosing.
    for tf in data:
        cells, _ = data[tf]
        res = {m: (cells[:, :, m, 0].sum(), cells[:, :, m, 1].sum(), cells[:, :, m, 2].sum(), cells[:, :, m, 4].sum(),
                   cells[:, :, m, 1].sum() - cells[:, :, m, 4].sum()) for m in list(A_MONTHS) + list(B_MONTHS)}
        print(f"BASELINE all strategies {tf}: A {fmt(summary(res, A_MONTHS))}")
        print(f"                         B {fmt(summary(res, B_MONTHS))}")
    rows.sort(key=lambda r: -r[1]['t'])
    print("\nTop 10 by stage A (2022-23) monthly t, and their stage B (2024-26):")
    for p, a, b in rows[:10]:
        print(f"  {str(p):42s} A: {fmt(a)}\n  {'':42s} B: {fmt(b)}")
    tb = np.array([b['t'] for _, _, b in rows])
    ta = np.array([a['t'] for _, a, _ in rows])
    print(f"\nAll {len(rows)} procedures, stage B monthly t: median {np.median(tb):+.2f}, best {tb.max():+.2f}, "
          f"share above 2: {np.mean(tb > 2):.0%}; stage A median {np.median(ta):+.2f}")
    print(f"Rank correlation of stage A and stage B t: {np.corrcoef(np.argsort(np.argsort(ta)), np.argsort(np.argsort(tb)))[0, 1]:+.2f}")
    chosen = rows[0]
    print(f"\nCHOSEN on stage A: {chosen[0]}\n  stage B: {fmt(chosen[2])}")
    np.save(os.path.join(D, 'wf_rows.npy'), np.array([(str(p), a['t'], b['t'], a['R'], b['R'], a['n'], b['n']) for p, a, b in rows], dtype=object), allow_pickle=True)
