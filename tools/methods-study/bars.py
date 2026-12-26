# Loads one coin's hourly history and turns it into 1h, 4h or daily bars with everything the
# other scripts need: taker-buy volume, funding paid per bar, the liquidity flag, the volume
# rank, the calendar and the session volume profiles.
#
# Data: <panel>/{o,h,l,c,qv,tbq,trades}.npy (hours x coins, float32, from 2020-01-01) with
# symbols.txt, and <funding>/<COIN>.npz (t seconds, r rate). See ../gainers-study.
import os
import numpy as np
from core import profile_sessions

T0 = 1577836800                      # 2020-01-01 00:00 UTC
MONTHS = 84                          # 2020-01 .. 2026-12
MIN_30D = 600e6                      # a signal counts while the coin traded this much in the last 30 days
_P = {}


def month_index(hours):
    d = np.datetime64('2020-01-01T00', 'h') + hours.astype('timedelta64[h]')
    return (d.astype('datetime64[M]') - np.datetime64('2020-01', 'M')).astype(np.int64)


def open_panel(panel):
    if panel in _P:
        return _P[panel]
    d = {k: np.load(f'{panel}/{k}.npy', mmap_mode='r') for k in ('o', 'h', 'l', 'c', 'qv', 'tbq', 'trades')}
    d['syms'] = open(f'{panel}/symbols.txt').read().split()
    rk = f'{panel}/rank30.npy'
    if not os.path.exists(rk):       # each day's rank by the 30-day volume up to the day before
        qv = np.nan_to_num(np.asarray(d['qv'], dtype=np.float64))
        T = qv.shape[0] // 24
        day = qv[:T * 24].reshape(T, 24, -1).sum(1)
        cs = np.vstack([np.zeros((1, day.shape[1])), np.cumsum(day, 0)])
        roll = np.zeros((T + 1, day.shape[1]))
        for k in range(1, T + 1):
            roll[k] = cs[k] - cs[max(0, k - 30)]
        r = np.empty_like(roll, dtype=np.int16)
        for k in range(T + 1):
            order = np.argsort(-roll[k], kind='stable')
            r[k, order] = np.arange(1, roll.shape[1] + 1)
        np.save(rk, r)
    d['rank'] = np.load(rk)
    _P[panel] = d
    return d


class Hours:
    """One coin's hourly history from its first full UTC day, gaps filled flat with no volume."""

    def __init__(self, panel, fund, j):
        d = open_panel(panel)
        self.sym = d['syms'][j]
        c = np.asarray(d['c'][:, j], dtype=np.float64)
        ok = np.flatnonzero(np.isfinite(c))
        self.n = 0
        if len(ok) < 24 * 40:
            return
        a = int((ok[0] + 23) // 24 * 24)
        z = int((ok[-1] + 1) // 24 * 24)
        if z - a < 24 * 40:
            return
        c = c[a:z]
        good = np.isfinite(c)
        ix = np.maximum.accumulate(np.where(good, np.arange(len(c)), 0))
        cc = c[ix]
        self.c = cc
        g = lambda k: np.asarray(d[k][a:z, j], dtype=np.float64)
        self.o = np.where(good, g('o'), cc)
        self.h = np.where(good, g('h'), cc)
        self.l = np.where(good, g('l'), cc)
        self.v = np.where(good, np.nan_to_num(g('qv')), 0.0)
        self.tb = np.where(good, np.nan_to_num(g('tbq')), 0.0)
        self.k = np.where(good, np.nan_to_num(g('trades')), 0.0)
        self.a, self.n = a, z - a
        cv = np.concatenate([[0.0], np.cumsum(self.v)])
        e = np.arange(1, self.n + 1)
        self.roll = cv[e] - cv[np.maximum(0, e - 720)]
        # funding per hour: rate x price at each settlement
        f = np.zeros(self.n + 1)
        p = f'{fund}/{self.sym}.npz'
        if os.path.exists(p):
            z_ = np.load(p)
            k = np.round(z_['t'] / 3600.0).astype(np.int64) - T0 // 3600 - a
            m = (k >= 0) & (k < self.n) & np.isfinite(z_['r'])
            np.add.at(f, k[m], z_['r'][m] * self.o[k[m]])
        self.fcum = np.cumsum(f)     # settlements at hour <= k
        self.day = (a + np.arange(self.n)) // 24
        self.rank = d['rank'][self.day, j]


class Bars:
    """Hours grouped into bars of `tf` hours, aligned to 00:00 UTC."""

    def __init__(self, H, tf):
        n = H.n // tf
        self.tf, self.n, self.sym = tf, n, H.sym
        r = lambda x: x[:n * tf].reshape(n, tf)
        self.o = r(H.o)[:, 0].copy()
        self.h = r(H.h).max(1)
        self.l = r(H.l).min(1)
        self.c = r(H.c)[:, -1].copy()
        self.v = r(H.v).sum(1)
        self.d = 2.0 * r(H.tb).sum(1) - self.v          # taker buys minus taker sells
        self.k = r(H.k).sum(1)
        self.hour = H.a + np.arange(n) * tf             # open time, hours since 2020-01-01
        self.liq = r(H.roll)[:, -1] >= MIN_30D
        self.top = r(H.rank)[:, -1] <= 20
        self.month = month_index(self.hour)
        self.FA = H.fcum[np.arange(n) * tf]             # funding settled up to the bar's open
        self.FM = H.fcum[np.minimum(np.arange(n) * tf + max(0, tf // 2), H.n)]   # up to mid-bar
        self.day = self.hour // 24
        self.hod = self.hour % 24
        # session = the period whose volume profile matters on this timeframe: 1h bars use the
        # UTC day, 4h bars the week (Monday 00:00), daily bars the calendar month.
        if tf == 1:
            s = self.day
        elif tf == 4:
            s = (self.day + 2) // 7                     # 2020-01-01 was a Wednesday
        else:
            s = self.month
        self.ses = (s - s[0]).astype(np.int64)
        hs = np.repeat(self.ses, tf)
        self.ns = int(self.ses[-1]) + 1
        self.prof = profile_sessions(H.h[:n * tf], H.l[:n * tf], H.v[:n * tf], hs, self.ns, 60, 0.70)
        # prior day (1h, 4h) or prior week (daily) high and low, known at the bar's open
        key = self.day if tf < 24 else (self.day + 2) // 7
        self.pkey = key
        self.pdh, self.pdl = prior_extremes(self.h, self.l, key)


def prior_extremes(h, l, key):
    u, first = np.unique(key, return_index=True)
    hi = np.maximum.reduceat(h, first)
    lo = np.minimum.reduceat(l, first)
    pos = np.searchsorted(u, key)
    ph = np.where(pos > 0, hi[np.maximum(pos - 1, 0)], np.nan)
    pl = np.where(pos > 0, lo[np.maximum(pos - 1, 0)], np.nan)
    return ph, pl
