# Echo + order flow exactly as the app trades it: scaled without funding (the app has no funding
# history), buy volumes possibly days late, positions under 1% of the money dropped, and what a
# live run sees each day: the last 300 days of the coins listed that day.
#   python3 live.py <echo data dir> <panel dir> [<file>]    with a file: also writes the inputs and
# targets of 40 live runs there, for live_check.cpp (the app's C++ against this).
import sys
from multiprocessing import Pool
import numpy as np
import practical as pr
from book import EXCLUDE, Book, _simulate, _target, stats
from flow import daily, ema
from flow2 import echo, ranks, raw, sides

SPANS = (10, 20, 30); G = {}


def unit0(B, W, lb=60):
    """flow2.unit with the book's own returns before funding."""
    net, _ = _simulate(W, B.R, np.zeros_like(B.F), 7e-4)
    s = np.array([net[max(0, t - lb + 1):t + 1].std(ddof=1) * 365 ** .5 if t >= 20 else np.nan for t in range(len(net))])
    k = np.concatenate([[np.nan], 1 / np.where(s[:-1] > 0, s[:-1], np.nan)]); return W * np.nan_to_num(np.minimum(k, 20.0))[:, None]


def weights(B, r, on, lag=0, floor=0.01, tv=0.8, gross=3.0):
    """The targets of every day, from the closes, volumes and buy shares alone."""
    late = lambda x: np.vstack([np.full((lag, x.shape[1]), np.nan), x[:-lag]]) if lag else x
    mix = np.round(sum(ranks(B, late(ema(r, n, on))) / 3 for n in SPANS), 9)      # equal sums of ranks are ties
    W = unit0(B, echo(B)) + unit0(B, raw(B, sides(B, mix, 3, .2), (3, 5, 8), 0))
    net, _ = _simulate(W, B.R, np.zeros_like(B.F), 7e-4)
    return pr.drop(np.where(B.has, _target(W, net, tv, 30, 1e9, gross), 0.0), floor)


class Window:
    """What a live run sees on day t: the last `n` days of the coins listed then."""
    def __init__(self, B, t, n=300):
        import pandas as pd
        a = t - n + 1; j = np.flatnonzero(B.has[t]); c = B.close.iloc[a:t + 1, j]; ret = c.pct_change(fill_method=None); has = c.notna(); qv = G['qv'].iloc[a:t + 1, j]
        el = has & (has.rolling(60, min_periods=60).sum() >= 60) & (qv.rolling(30, min_periods=15).median() >= 20e6)
        sd = lambda L: (lambda s: s.where(s > 1e-6))(ret.rolling(L, min_periods=L // 2).std()); v = ret.rolling(30, min_periods=15).std()
        St = sum(np.tanh(2.5 * c.pct_change(L, fill_method=None) / (v * np.sqrt(L))) for L in (7, 14, 28, 56)) / 4
        self.iv = (sum(1.0 / sd(L) for L in (10, 15, 20, 30)) / 4).fillna(0.0).to_numpy(); self.iv = np.where(np.isfinite(self.iv) & St.notna().to_numpy(), self.iv, 0.0)
        self.trend = St.fillna(0.0).to_numpy(); self.elig = el.to_numpy(); self.R = ret.fillna(0.0).to_numpy(); self.F = np.zeros_like(self.R); self.has = has.to_numpy(); self.a, self.j = a, j


def seen(t):
    B = G['B']; w = Window(B, t); q = np.zeros(len(B.cols)); q[w.j] = weights(w, G['r'][w.a:t + 1][:, w.j], G['on'][w.a:t + 1][:, w.j])[-1]
    return np.abs(q - np.where(B.has[t], G['T'][t], 0)).max(), np.abs(q).sum(), np.abs(G['T'][t]).sum(), np.abs(q - np.where(B.has[t], G['T'][t], 0)).sum()


if __name__ == '__main__':
    import pandas as pd
    f = lambda x, P: ' -> '.join(f'{stats(x[q])[0]:+5.0%} Sharpe {stats(x[q])[1]:.2f} worst {stats(x[q])[2]:4.0%}' for q in P)
    EXCLUDE.update(('BTC', 'ETH')); out = {}
    for dv in (20e6, 50e6, 100e6):
        B = Book(sys.argv[1], min_dvol=dv); V, TB, _ = daily(sys.argv[2], B); on = V > 0; r = np.where(on, (2 * TB - V) / np.where(on, V, 1), 0.0)
        P = (B.days('2020-04-03', '2023-12-31'), B.days('2024-01-01', '2026-11-30')); Y = [B.days(f'{y}-01-01' if y > 2020 else '2020-04-03', f'{y}-12-31') for y in range(2020, 2027)]
        print(f'coins with a median volume of {dv / 1e6:.0f}M USDT a day or more ({B.elig[P[0]].sum(1).mean():.0f} -> {B.elig[P[1]].sum(1).mean():.0f} a day), an account of $200:')
        e = pr.replay(np.where(B.has, _target(echo(B), _simulate(echo(B), B.R, np.zeros_like(B.F), 7e-4)[0], .8, 30, 6.0, 3.0), 0.0), B.R, B.F, B.has, 200.0, .1, 5.0, 7e-4)
        print(f'  Echo alone                    {f(e[0], P)}   by year {" ".join(f"{stats(e[0][q])[1]:+.2f}" for q in Y)}')
        for lag in (0, 1, 2):
            T = weights(B, r, on, lag); x = pr.replay(T, B.R, B.F, B.has, 200.0, .1, 5.0, 7e-4)
            print(f'  Echo + flow, data {lag} days late {f(x[0], P)}   by year {" ".join(f"{stats(x[0][q])[1]:+.2f}" for q in Y)}   coins {x[2][P[1]].mean():.0f}')
            if dv == 20e6: out[lag] = T
    B = Book(sys.argv[1]); V, TB, _ = daily(sys.argv[2], B); on = V > 0; r = np.where(on, (2 * TB - V) / np.where(on, V, 1), 0.0)
    G.update(B=B, r=r, on=on, T=weights(B, r, on), qv=pd.read_pickle(f'{sys.argv[1]}/qv.pkl')[B.cols])
    days = np.linspace(400, len(B.R) - 30, 60).astype(int)
    with Pool(4) as p: d = np.array(p.map(seen, days, chunksize=4))
    if len(sys.argv) > 3:
        with open(sys.argv[3], 'w') as out:
            num = lambda x: 'nan' if x != x else repr(float(x))
            for i, t in enumerate(np.linspace(420, len(B.R) - 1, 40).astype(int)):
                w = Window(B, t); a = w.a; lag = i % 3; R, O = r[a:t + 1][:, w.j], on[a:t + 1][:, w.j]; T = weights(w, R, O, lag)[-1]
                out.write(f'run {len(w.j)} {t + 1 - a} {lag} {int(B.index[a].timestamp())}\n')
                C, Q = B.close.to_numpy()[a:t + 1][:, w.j], G['qv'].to_numpy()[a:t + 1][:, w.j]
                for k, j in enumerate(w.j):
                    out.write(f'{B.cols[j]} {num(T[k])}\n' + ' '.join(map(num, C[:, k])) + '\n' + ' '.join(map(num, Q[:, k])) + '\n' + ' '.join(num(x) if o else 'nan' for x, o in zip(R[:, k], O[:, k])) + '\n')
    print(f'what a live run sees (300 days, coins listed that day) against the full history, 60 days: largest difference of a target {d[:, 0].max():.4f}, on average {d[:, 0].mean():.4f}; '
          f'sum of differences {d[:, 3].mean():.3f} of a gross of {d[:, 2].mean():.2f}')
