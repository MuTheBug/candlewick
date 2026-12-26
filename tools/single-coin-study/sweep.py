# Each coin on its own: about 1,200 strategy variants per coin, on 1h, 4h and daily bars, as
# equity curves with costs and funding.
#
#   python3 -I sweep.py <1h panel dir> <funding dir> <out dir> [processes]
#
# Coins: every Binance USDT-M perpetual listed by 2021-01-01 that traded 20M+ USDT a day in
# December 2023, which is known before the test years begin. Coins delisted later are kept
# until their last day.
#
# Variants: trend (close over an EMA or SMA, EMA crosses, Donchian channels, Supertrend,
# momentum, MACD), mean reversion (RSI, Bollinger fades) and breakouts (Bollinger, Keltner),
# each long only, short only, or both. Daily bars add the day of the week and buy-and-hold; 1h
# bars add hours of the day. Signals are read at a bar's close and traded at that close.
#
# Each trade pays 0.055% fee and 0.02% slippage on each side. Funding is paid or received at
# every funding time held. Size is 1x the account (no leverage); returns compound.
#
# Writes one <coin>.npz per coin:
#   A, B           variant x (Sharpe, CAGR, max drawdown, entries, days) for
#                  2020-23 (after a 210-day warm-up) and 2024-01..2026-11
#   wf_roll, wf_all
#                  daily log returns, 2022-01-01 on, of a walk-forward pick. Each January it takes
#                  the variant with the best Sharpe over the 2 years before (roll) or over all the
#                  years before (all).
#   wf_pick_roll, wf_pick_all
#                  the picks, one per year
#   hold           the coin's daily log returns held long
#   bestA          the daily log returns of the variant with the best Sharpe on 2020-23
#   dsr            the deflated Sharpe ratio of that variant on 2020-23
# and variants.txt, the variants in order.
import datetime as dt, math, os, sys
from multiprocessing import Pool
import numpy as np
import numba as nb
from scipy.stats import norm, skew, kurtosis

PANEL, FUND, OUT = sys.argv[1:4]
PROCS = int(sys.argv[4]) if len(sys.argv) > 4 else 4
T0 = 1577836800
NDAYS = 2526            # 2020-01-01 .. 2026-11-30
A_END = 1461            # first day of 2024
WARM = 210              # days of warm-up before a coin's results count
COST = 0.00055 + 0.0002
MIN_ENTRIES = 10        # entries on 2020-23 for a variant to be chosen (buy-and-hold excepted)
WF_YEARS = (2022, 2023, 2024, 2025, 2026)


def day_of(y):
    return (dt.date(y, 1, 1) - dt.date(2020, 1, 1)).days


# ---------------------------------------------------------------- indicators
@nb.njit(cache=True)
def ema(x, n):
    o = np.empty_like(x); a = 2.0 / (n + 1); o[0] = x[0]
    for i in range(1, len(x)):
        o[i] = a * x[i] + (1 - a) * o[i - 1]
    return o


@nb.njit(cache=True)
def rma(x, n):
    o = np.empty_like(x); o[0] = x[0]
    for i in range(1, len(x)):
        o[i] = o[i - 1] + (x[i] - o[i - 1]) / n
    return o


@nb.njit(cache=True)
def sma(x, n):
    o = np.empty_like(x); s = 0.0
    for i in range(len(x)):
        s += x[i]
        if i >= n:
            s -= x[i - n]
        o[i] = s / min(i + 1, n)
    return o


@nb.njit(cache=True)
def rollstd(x, n):
    o = np.zeros_like(x)
    for i in range(len(x)):
        a = max(0, i - n + 1); m = 0.0
        for k in range(a, i + 1):
            m += x[k]
        m /= (i + 1 - a); v = 0.0
        for k in range(a, i + 1):
            v += (x[k] - m) ** 2
        o[i] = math.sqrt(v / (i + 1 - a))
    return o


@nb.njit(cache=True)
def atr(h, l, c, n):
    tr = np.empty_like(c); tr[0] = h[0] - l[0]
    for i in range(1, len(c)):
        tr[i] = max(h[i] - l[i], abs(h[i] - c[i - 1]), abs(l[i] - c[i - 1]))
    return rma(tr, n)


@nb.njit(cache=True)
def rsi(c, n):
    g = np.zeros_like(c); d = np.zeros_like(c)
    for i in range(1, len(c)):
        ch = c[i] - c[i - 1]
        if ch > 0:
            g[i] = ch
        else:
            d[i] = -ch
    ag = rma(g, n); ad = rma(d, n); o = np.empty_like(c)
    for i in range(len(c)):
        o[i] = 100.0 if ad[i] == 0 else 100.0 - 100.0 / (1.0 + ag[i] / ad[i])
    return o


@nb.njit(cache=True)
def prevmax(x, n):  # max of the n bars before this one
    o = np.empty_like(x); o[0] = np.inf
    for i in range(1, len(x)):
        m = -np.inf
        for k in range(max(0, i - n), i):
            m = max(m, x[k])
        o[i] = m
    return o


@nb.njit(cache=True)
def prevmin(x, n):
    o = np.empty_like(x); o[0] = -np.inf
    for i in range(1, len(x)):
        m = np.inf
        for k in range(max(0, i - n), i):
            m = min(m, x[k])
        o[i] = m
    return o


# ---------------------------------------------------------------- signals: +1 long, -1 short, 0 flat
@nb.njit(cache=True)
def above(a, b):
    o = np.empty(len(a), np.int8)
    for i in range(len(a)):
        o[i] = 1 if a[i] > b[i] else -1
    return o


@nb.njit(cache=True)
def legs(enter_l, exit_l, enter_s, exit_s):
    # Two independent legs: a long held from enter_l until exit_l, a short from enter_s until exit_s.
    n = len(enter_l); o = np.zeros(n, np.int8); L = 0; S = 0
    for i in range(n):
        if L and exit_l[i]:
            L = 0
        if S and exit_s[i]:
            S = 0
        if not L and enter_l[i]:
            L = 1
        if not S and enter_s[i]:
            S = 1
        if L and S:  # both legs at once: stay flat
            o[i] = 0
        else:
            o[i] = L - S
    return o


@nb.njit(cache=True)
def supertrend(h, l, c, n, mult):
    a = atr(h, l, c, n); o = np.empty(len(c), np.int8)
    up = (h[0] + l[0]) / 2 - mult * a[0]; dn = (h[0] + l[0]) / 2 + mult * a[0]; d = 1
    o[0] = 1
    for i in range(1, len(c)):
        mid = (h[i] + l[i]) / 2
        nu = mid - mult * a[i]; nd = mid + mult * a[i]
        up = max(nu, up) if c[i - 1] > up else nu
        dn = min(nd, dn) if c[i - 1] < dn else nd
        if d == 1 and c[i] < up:
            d = -1
        elif d == -1 and c[i] > dn:
            d = 1
        o[i] = d
    return o


@nb.njit(cache=True)
def daily(p, r, f, dayidx, cost, ndays):
    # Daily log returns and entries. p[i] is the position from bar i's close to bar i+1's close.
    dl = np.zeros(ndays); ent = np.zeros(ndays, np.int32)
    for i in range(1, len(p)):
        q = p[i - 1]
        ret = q * r[i] - q * f[i] - cost * abs(p[i] - q)
        if ret < -0.99:
            ret = -0.99
        dl[dayidx[i]] += math.log1p(ret)
        if p[i] != 0 and p[i] != q:
            ent[dayidx[i]] += 1
    return dl, ent


# ---------------------------------------------------------------- the variants
def base_signals(o, h, l, c, tf, day0):
    """(name, signal, directions) for one bar length; tf in hours."""
    out = []
    for L in (10, 20, 30, 50, 75, 100, 150, 200):
        out.append((f'close over EMA {L}', above(c, ema(c, L)), 'lsb'))
        out.append((f'close over SMA {L}', above(c, sma(c, L)), 'lsb'))
    for fa in (5, 10, 20, 30, 50):
        for sl in (20, 50, 100, 150, 200):
            if sl >= 1.5 * fa:
                out.append((f'EMA {fa}/{sl} cross', above(ema(c, fa), ema(c, sl)), 'lsb'))
    for N in (10, 20, 30, 55, 100):
        for M in sorted({max(2, N // 4), max(2, N // 2), N}):
            hhN, llN, hhM, llM = prevmax(h, N), prevmin(l, N), prevmax(h, M), prevmin(l, M)
            out.append((f'Donchian {N}/{M}', legs(c > hhN, c < llM, c < llN, c > hhM), 'lsb'))
    for n in (10, 14, 21):
        for m in (1.5, 2.0, 2.5, 3.0, 4.0):
            out.append((f'Supertrend {n} x{m:g}', supertrend(h, l, c, n, m), 'lsb'))
    for N in (5, 10, 20, 30, 50, 90, 120, 180):
        past = np.concatenate([np.full(N, c[0]), c[:-N]])
        out.append((f'momentum {N}', np.sign(c - past).astype(np.int8), 'lsb'))
    for fa, sl, sg in ((12, 26, 9), (8, 21, 5), (5, 35, 5), (19, 39, 9), (24, 52, 18)):
        m = ema(c, fa) - ema(c, sl)
        out.append((f'MACD {fa}/{sl}/{sg} over signal', above(m, ema(m, sg)), 'lsb'))
        out.append((f'MACD {fa}/{sl} over 0', above(m, np.zeros_like(m)), 'lsb'))
    for n in (2, 3, 5, 14):
        x = rsi(c, n)
        for lo in (10, 20, 30):
            hi = 100 - lo
            out.append((f'RSI {n} under {lo} / over {hi}, out at 50', legs(x < lo, x > 50, x > hi, x < 50), 'lsb'))
            out.append((f'RSI {n} under {lo} / over {hi}, held to the other side', legs(x < lo, x > hi, x > hi, x < lo), 'lsb'))
    for n in (20, 50, 100):
        mid, sd = sma(c, n), rollstd(c, n)
        for k in (1.5, 2.0, 2.5):
            up, dn = mid + k * sd, mid - k * sd
            out.append((f'Bollinger {n} x{k:g} fade', legs(c < dn, c > mid, c > up, c < mid), 'lsb'))
            out.append((f'Bollinger {n} x{k:g} breakout', legs(c > up, c < mid, c < dn, c > mid), 'lsb'))
    for n in (20, 50):
        mid, a = ema(c, n), atr(h, l, c, n)
        for k in (1.0, 1.5, 2.0, 3.0):
            out.append((f'Keltner {n} x{k:g} breakout', legs(c > mid + k * a, c < mid, c < mid - k * a, c > mid), 'lsb'))
    nb_ = len(c)
    if tf == 24:
        wd = (day0 + np.arange(1, nb_ + 1) + 2) % 7  # weekday (Mon 0) of the next bar; 2020-01-01 was a Wednesday
        for w, nm in enumerate(('Mondays', 'Tuesdays', 'Wednesdays', 'Thursdays', 'Fridays', 'Saturdays', 'Sundays')):
            out.append((f'only on {nm}', (wd == w).astype(np.int8), 'ls'))
        out.append(('only at weekends', (wd >= 5).astype(np.int8), 'ls'))
        out.append(('only on weekdays', (wd < 5).astype(np.int8), 'ls'))
        out.append(('buy and hold', np.ones(nb_, np.int8), 'l'))
    if tf == 1:
        hr = (np.arange(1, nb_ + 1)) % 24  # hour (UTC) of the next bar; bars start on a day boundary
        for h0 in (0, 4, 8, 12, 16, 20):
            for ln in (4, 8):
                inw = ((hr - h0) % 24) < ln
                out.append((f'only {h0:02d}:00-{(h0 + ln) % 24:02d}:00 UTC', inw.astype(np.int8), 'ls'))
    return out


DIRS = {'l': 'long only', 's': 'short only', 'b': 'long and short'}


def variants_of(o, h, l, c, tf, day0):
    for name, s, dirs in base_signals(o, h, l, c, tf, day0):
        for d in dirs:
            p = np.maximum(s, 0) if d == 'l' else (np.minimum(s, 0) if d == 's' else s)
            yield f"{'daily' if tf == 24 else str(tf) + 'h'} | {name} | {DIRS[d]}", p.astype(np.int8)


# ---------------------------------------------------------------- one coin
def bars(o, h, l, c, f, tf):
    if tf == 1:
        return o, h, l, c, f
    n = len(c) // tf
    R = lambda x: x[:n * tf].reshape(n, tf)
    return R(o)[:, 0], R(h).max(1), R(l).min(1), R(c)[:, -1], R(f).sum(1)


def metrics(dl, ent, a, b):
    """Sharpe, CAGR, max drawdown, entries and days of each variant (rows of dl) over days a..b-1."""
    x = dl[:, a:b]; n = b - a
    if n < 30:
        return np.full((len(dl), 5), np.nan)
    m, s = x.mean(1), x.std(1)
    sharpe = np.where(s > 0, m / np.where(s > 0, s, 1) * math.sqrt(365), 0.0)
    cagr = np.expm1(x.sum(1) * 365.0 / n)
    cum = np.cumsum(x, 1)
    dd = np.max(np.maximum.accumulate(np.maximum(cum, 0), 1) - cum, 1)
    return np.stack([sharpe, cagr, -np.expm1(-dd), ent[:, a:b].sum(1), np.full(len(dl), n)], 1)


def pick(dl, ent, a, b, hold_rows):
    x = dl[:, a:b]
    if b - a < 365:
        return -1
    s = x.std(1)
    sh = np.where(s > 0, x.mean(1) / np.where(s > 0, s, 1), -np.inf)
    ok = (ent[:, a:b].sum(1) >= MIN_ENTRIES * (b - a) / 1461) | hold_rows
    sh[~ok] = -np.inf
    return int(np.argmax(sh))


def deflated_sharpe(x_best, sr_all):
    """Bailey and Lopez de Prado's deflated Sharpe ratio (daily), for the best of len(sr_all) trials."""
    N = len(sr_all); T = len(x_best)
    sr = x_best.mean() / x_best.std()
    g = 0.5772156649
    sr0 = math.sqrt(np.var(sr_all)) * ((1 - g) * norm.ppf(1 - 1 / N) + g * norm.ppf(1 - 1 / (N * math.e)))
    sk, ku = skew(x_best), kurtosis(x_best, fisher=False)
    den = math.sqrt(max(1 - sk * sr + (ku - 1) / 4 * sr ** 2, 1e-12))
    return float(norm.cdf((sr - sr0) * math.sqrt(T - 1) / den))


def one_coin(job):
    sym, j, first, last = job
    o, h, l, c = (np.load(os.path.join(PANEL, k + '.npy'), mmap_mode='r')[:, j].astype(np.float64) for k in 'ohlc')
    T = len(c)
    # Forward-fill missing hours (the price stands still, nothing trades).
    for i in range(first + 1, last + 1):
        if np.isnan(c[i]):
            c[i] = c[i - 1]; o[i] = h[i] = l[i] = c[i]
    s = -(-first // 24) * 24; e = ((last + 1) // 24) * 24
    f = np.zeros(T)
    fp = os.path.join(FUND, sym + '.npz')
    if os.path.exists(fp):
        z = np.load(fp)
        k = np.round(z['t'] / 3600.0).astype(np.int64) - T0 // 3600 - 1
        ok = (k >= 0) & (k < T)
        np.add.at(f, k[ok], np.nan_to_num(z['r'][ok]))
    day0 = s // 24
    rows, names, ents = [], [], []
    for tf in (1, 4, 24):
        bo, bh, bl, bc, bf = bars(o[s:e], h[s:e], l[s:e], c[s:e], f[s:e], tf)
        r = np.zeros(len(bc)); r[1:] = bc[1:] / bc[:-1] - 1
        dayidx = (day0 + (np.arange(len(bc)) * tf) // 24).astype(np.int64)
        for name, p in variants_of(bo, bh, bl, bc, tf, day0):
            dl, ent = daily(p, r, bf, dayidx, COST, NDAYS)
            rows.append(dl); ents.append(ent); names.append(name)
    dl = np.array(rows); ent = np.array(ents)
    d0, d1 = day0 + WARM, e // 24
    hold_rows = np.array([n.endswith('buy and hold | long only') for n in names])
    A = metrics(dl, ent, d0, min(A_END, d1)); B = metrics(dl, ent, max(A_END, d0), d1)
    ib = pick(dl, ent, d0, min(A_END, d1), hold_rows)
    out = dict(A=A.astype(np.float32), B=B.astype(np.float32), hold=dl[hold_rows][0].astype(np.float32),
               d0=d0, d1=d1, bestA_index=ib)
    if ib >= 0:
        x = dl[ib, d0:A_END]
        xs = dl[:, d0:A_END]; sd = xs.std(1)
        okA = (ent[:, d0:A_END].sum(1) >= MIN_ENTRIES * (A_END - d0) / 1461) | hold_rows
        sr_all = np.where(sd > 0, xs.mean(1) / np.where(sd > 0, sd, 1), 0)[okA]
        out['dsr'] = deflated_sharpe(x, sr_all)
        out['bestA'] = dl[ib].astype(np.float32)
        out['trials'] = int(okA.sum())
    for mode in ('roll', 'all'):
        wf = np.zeros(NDAYS); picks = []
        for y in WF_YEARS:
            a = day_of(y); b = day_of(y + 1) if y < 2026 else NDAYS
            lo = max(d0, day_of(y - 2) if mode == 'roll' else d0)
            k = pick(dl, ent, lo, a, hold_rows) if a > d0 else -1
            picks.append(k)
            if k >= 0:
                wf[a:b] = dl[k, a:b]
        out['wf_' + mode] = wf.astype(np.float32); out['wf_pick_' + mode] = np.array(picks)
    np.savez_compressed(os.path.join(OUT, sym + '.npz'), **out)
    return sym, names


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    syms = [x.strip() for x in open(os.path.join(PANEL, 'symbols.txt'))]
    c = np.load(os.path.join(PANEL, 'c.npy'), mmap_mode='r'); qv = np.load(os.path.join(PANEL, 'qv.npy'), mmap_mode='r')
    cut = day_of(2021) * 24; dec = (day_of(2024) - 31) * 24
    vol = np.nan_to_num(np.asarray(qv[dec:dec + 31 * 24], float)).sum(0) / 31
    jobs = []
    for j, sym in enumerate(syms):
        v = ~np.isnan(np.asarray(c[:, j]))
        if not v.any():
            continue
        first, last = int(np.argmax(v)), int(len(v) - 1 - np.argmax(v[::-1]))
        if first <= cut and vol[j] >= 20e6 and last > day_of(2024) * 24:
            jobs.append((sym, j, first, last))
    print(len(jobs), 'coins', flush=True)
    with Pool(PROCS) as pool:
        for i, (sym, names) in enumerate(pool.imap_unordered(one_coin, jobs)):
            print(i + 1, sym, len(names), 'variants', flush=True)
    open(os.path.join(OUT, 'variants.txt'), 'w').write('\n'.join(names) + '\n')
    open(os.path.join(OUT, 'coins.txt'), 'w').write('\n'.join(j[0] for j in jobs) + '\n')
