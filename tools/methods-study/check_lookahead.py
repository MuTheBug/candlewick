# Proves that no detector looks ahead: the signals and states of a history cut at a random day must
# equal those of the full history up to that day.
#   python3 check_lookahead.py <panel dir> <funding dir> [coins...]
import copy, sys, time
import numpy as np
import bars, methods

panel, fund = sys.argv[1:3]
P = bars.open_panel(panel)
want = sys.argv[3:] or ['BTCUSDT', 'SOLUSDT', 'DOGEUSDT', '1000PEPEUSDT', 'LUNAUSDT']
rng = np.random.default_rng(7)


def cut(H, n):
    G = copy.copy(H)
    for k in ('c', 'o', 'h', 'l', 'v', 'tb', 'k', 'roll', 'day', 'rank'):
        setattr(G, k, getattr(H, k)[:n])
    G.fcum = H.fcum[:n + 1]; G.n = n
    return G


bad = tot = 0
for sym in want:
    if sym not in P['syms']:
        print('no', sym); continue
    H = bars.Hours(panel, fund, P['syms'].index(sym))
    for tf in (1, 4, 24):
        for size in range(3):
            def run(h):
                B = bars.Bars(h, tf); mk = np.sign(np.sin(np.arange(B.n) / 50.0))
                X = methods.Ctx(B, h, {0: mk, 1: mk, 2: mk})
                return B, *methods.signals(X, size)
            t = time.time(); B, S, st = run(H); t = time.time() - t
            for _ in range(3):
                days = int(rng.integers(H.n // 48, H.n // 24)); b2, S2, st2 = run(cut(H, days * 24)); n = b2.n
                for (m, nm, L, x), (_, _, L2, x2) in zip(S, S2):
                    k = L[0] < n; tot += 1
                    same = len(L2[0]) == k.sum() and all(np.array_equal(p[k], q, equal_nan=True) for p, q in zip(L, L2)) \
                        and np.array_equal(x[:n], x2, equal_nan=True)
                    if not same:
                        bad += 1; print('LOOKS AHEAD', sym, tf, size, m, nm, k.sum(), len(L2[0]))
                for k in st:
                    tot += 1
                    if not np.allclose(st[k][:n], st2[k], equal_nan=True, atol=1e-9):
                        bad += 1; print('STATE LOOKS AHEAD', sym, tf, size, k)
        print(f'{sym} {tf}h bars={B.n} last run {t:.2f}s signals=' + ' '.join(f'{len(L[0])}' for _, _, L, _ in S), flush=True)
print('checked', tot, 'series, mismatches', bad)
