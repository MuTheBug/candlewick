"""Trade-by-trade simulator on hourly candles. Entries and exits are seen at an hourly close and filled `delay` hours later at that close, with fee, slippage and funding.
Risk per trade: `risk` of equity is lost if price goes `stop` daily volatilities against the entry. trail: the stop follows the best close at that distance. One position per coin."""
import numpy as np, pandas as pd, numba as nb
@nb.njit(cache=True, fastmath=False)
def run(c, vol, U, cost, fund, L, S, stop, trail, tmax, risk, cap, gmax, delay, mult, mscale, XL, XS):
    T, N = c.shape; w = np.zeros(N); ent = np.zeros(N); best = np.zeros(N); sd = np.zeros(N); age = np.zeros(N, nb.int64); eqd = np.zeros(T // 24); net = np.zeros(T); gross = np.zeros(T); last = np.zeros(N); pend = np.zeros((delay + 1, N), nb.int8); nt = 0; psum = 0.; wins = 0; pnl = np.zeros(N)
    for t in range(1, T):
        p = 0.; k = 0.; slot = t % (delay + 1)
        for i in range(N):                                     # 1. mark positions
            if w[i] != 0.:
                x = c[t, i]
                if np.isfinite(x): r = x / last[i] - 1.; last[i] = x
                else: r = 0.
                g = w[i] * r - w[i] * (fund[t, i] if np.isfinite(fund[t, i]) else 0.); p += g; pnl[i] += g; w[i] *= 1. + r; age[i] += 1
                if not np.isfinite(x) and age[i] > 0 and t + 1 < T and not np.isfinite(c[t + 1, i]): k += abs(w[i]) * .01; w[i] = 0.; nt += 1       # stopped trading: out at the last price, 1% worse
        G = np.abs(w).sum()
        for i in range(N):                                     # 2. fills ordered `delay` hours ago
            o = pend[(t - delay) % (delay + 1), i] if delay else 0
            if o != 0 and np.isfinite(c[t, i]):
                if o == 2 and w[i] != 0.: k += abs(w[i]) * cost[t, i] * mult; pnl[i] -= abs(w[i]) * cost[t, i]; nt += 1; psum += pnl[i]; wins += pnl[i] > 0; G -= abs(w[i]); w[i] = 0.
                elif (o == 1 or o == -1) and w[i] == 0.:
                    s = vol[t, i] * 24 ** .5; z = min(risk * mscale[t] / (stop * s), cap, max(0., gmax - G))
                    if z > 1e-4: w[i] = o * z; ent[i] = best[i] = last[i] = c[t, i]; sd[i] = s; age[i] = 0; G += z; k += z * cost[t, i] * mult; pnl[i] = -z * cost[t, i]
        e = 1. + p - k; net[t] = p - k
        if e < .05: e = .05
        for i in range(N): w[i] /= e
        gross[t] = np.abs(w).sum()
        for i in range(N):                                     # 3. decisions at this close
            o = 0
            if w[i] != 0. and np.isfinite(c[t, i]):
                q = 1. if w[i] > 0 else -1.; x = c[t, i]
                if q * (x - best[i]) > 0: best[i] = x
                ref = best[i] if trail else ent[i]
                if q * np.log(x / ref) < -stop * sd[i] or (tmax and age[i] >= tmax) or (q > 0 and XL[t, i]) or (q < 0 and XS[t, i]): o = 2
            elif w[i] == 0. and U[t, i]:
                if L[t, i]: o = 1
                elif S[t, i]: o = -1
            pend[slot, i] = o
            # delay 0 is not supported on purpose: a close cannot be both seen and traded
    return net, gross, nt, wins
def daily(net): return np.prod(1 + net[: len(net) // 24 * 24].reshape(-1, 24), 1) - 1
def rep(x, d, a, b):   # daily returns -> the monthly view
    m = (d >= a) & (d < b); y = x[m]; mo = pd.Series(1 + y).groupby([d[m].year, d[m].month]).prod().values - 1; eq = np.cumprod(1 + y); dd = (eq / np.maximum.accumulate(np.r_[1, eq])[1:] - 1).min(); g = eq[-1] ** (1 / len(mo)) - 1 if eq[-1] > 0 else -1
    return dict(month=g, won=(mo > 0).mean(), worst=mo.min(), dd=dd, sharpe=y.mean() / max(y.std(), 1e-9) * 365 ** .5, vol=y.std() * 365 ** .5)
def fmt(r): return f"{r['month']:+.1%}/mo won {r['won']:.0%} worst {r['worst']:+.0%} DD {r['dd']:.0%} SR {r['sharpe']:.2f}"
