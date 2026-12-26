# The rules as the app trades them: every trade of trend_trades (the app's own backtest engine), with
# funding, on the coins that traded 600M USDT in the 30 days before.
#   python3 rules.py <panel dir> <funding dir> <trend_trades prefix> <hours per bar> [together]
# together: one line for all the rules in the file instead of one each (the app's trend rules).
import os, sys
import numpy as np
import bars

panel, fund, prefix, tf = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])      # grids.py sets its own
P = bars.open_panel(panel); T = 60624


def load():
    X = np.fromfile(prefix + '.bin', dtype=np.float32).reshape(-1, 9)
    rule, coin, hour, e, x = (X[:, k].astype(np.int64) for k in range(5)); d, R, stop = X[:, 5], X[:, 6].astype(float), X[:, 7]
    last = np.minimum(hour + tf - 1, T - 1); rank = P['rank'][last // 24, coin]
    out = np.zeros(len(X))
    for j in np.unique(coin):
        p = f'{fund}/{P["syms"][j]}.npz'
        if not os.path.exists(p): continue
        z = np.load(p); h = np.round(z['t'] / 3600).astype(np.int64) - bars.T0 // 3600; k = (h >= 0) & (h < T) & np.isfinite(z['r'])
        f = np.zeros(T + 1); np.add.at(f, h[k] + 1, z['r'][k]); f = np.cumsum(f); m = coin == j      # f[q]: settled before hour q
        out[m] = f[np.minimum(x[m], T - 1) + 1] - f[e[m] + 1]
    mon = bars.month_index(hour)
    return rule, coin, mon, d, np.clip(R - d * out / stop, -3, 10), rank


def line(R, m, a, z):
    k = (m >= a) & (m < z); n = z - a; s = np.bincount(m[k] - a, R[k], n); sd = s.std(ddof=1)
    return k.sum(), R[k].mean() if k.any() else 0.0, s.mean() / sd * n ** .5 if sd > 0 else 0.0


if __name__ == '__main__':
    names = [l.split('\t')[0] for l in open(prefix + '.names.txt').read().splitlines()]
    rule, coin, mon, d, R, rank = load(); one = len(sys.argv) > 5
    for lab, u in (('20 biggest coins', rank <= 20), ('all coins', rank > 0)):
        print(f'== {tf}h, {lab}: R per trade (monthly t, trades) 2020-23 -> 2024-26, longs / shorts, by year')
        for r in ([None] if one else range(len(names))):
            k = u if r is None else u & (rule == r)
            if not k.any(): continue
            a, b = line(R[k], mon[k], 0, 48), line(R[k], mon[k], 48, 83); q = k & (mon >= 48) & (mon < 83)
            yr = ' '.join(f'{R[q & (mon // 12 == y)].mean():+.2f}' for y in (4, 5, 6))
            print(f'{(names[r] if r is not None else "the " + str(len(names)) + " rules")[:72]:72s} {a[1]:+.3f} (t {a[2]:+.1f}, {a[0]:6d}) -> {b[1]:+.3f} (t {b[2]:+.1f}, {b[0]:6d})   {R[q & (d > 0)].mean():+.2f} / {R[q & (d < 0)].mean():+.2f}   {yr}')
