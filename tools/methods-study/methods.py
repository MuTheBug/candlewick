# Runs the twelve methods on one coin's bars. signals(B, size) gives every setup's signal list in
# both directions with its stop, target and exit state; states(B, size) gives what each method says
# about every bar (+1 up .. -1 down), for filters, votes, models and books.
import numpy as np
from core import atr, ema, sma, meanstd, rmax, rmin, prev, njit, profile_sessions
import methods_a as A
import methods_b as Bm

METHODS = {'SMC/ICT': A.SMC, 'Market profile': A.AMT, 'Dow': A.DOW, 'Harmonics': A.HARM, 'Gann': A.GANN,
           'VSA': A.VSA, 'Ichimoku': Bm.ICHI, 'Point & figure': Bm.PNF, 'Pitchfork': Bm.FORK,
           'Wolfe': Bm.WOLFE, 'Renko': Bm.RENKO, 'Order flow': Bm.FLOW}
SIZES = ('small', 'medium', 'large')
SWING = (3, 5, 10)
ICHI_LEN = ((5, 15, 30), (9, 26, 52), (20, 60, 120))
BOX = (0.5, 1.0, 2.0)
HILO = (3, 10, 20)
FORK_S = (3, 6, 12)
HARM_S = (3, 5, 8)
VSA_RV = (1.5, 2.0, 3.0)
FLOW_Z = (1.5, 2.0, 2.5)
FLOW_N = (10, 20, 50)


@njit
def last_dir(n, idx, dr):
    o = np.zeros(n); k = 0; d = 0.0
    for i in range(n):
        while k < len(idx) and idx[k] == i:
            d = dr[k]; k += 1
        o[i] = d
    return o




class Ctx:
    """Shared series of one coin and timeframe."""

    def __init__(self, B, H, market):
        self.B = B
        o, h, l, c, v = B.o, B.h, B.l, B.c, B.v
        self.n = len(c)
        self.long = (o, h, l, c)
        self.short = (-o, -l, -h, -c)
        self.at = atr(h, l, c, 14)
        self.e200 = ema(c, 200)
        self.side200 = np.where(np.isfinite(self.e200), np.sign(c - self.e200), 0).astype(np.int64)
        self.hh20, self.ll20 = prev(rmax(h, 20)), prev(rmin(l, 20))
        self.vavg = prev(sma(v, 20))
        self.ma50 = sma(c, 50)
        self.market = market                         # {size: +1/0/-1 per bar} BTC and ETH by Dow's rule
        self.dr = np.where(v > 0, B.d / np.where(v > 0, v, 1), 0.0)
        m, s = meanstd(self.dr, 50)
        self.z = np.where(s > 0, (self.dr - m) / np.where(s > 0, s, 1), 0.0); self.z[~np.isfinite(m)] = np.nan
        ts = np.where(B.k > 0, v / np.where(B.k > 0, B.k, 1), 0.0)
        m, s = meanstd(ts, 50)
        self.tz = np.where(s > 0, (ts - m) / np.where(s > 0, s, 1), 0.0); self.tz[~np.isfinite(m)] = 0.0
        self.cvd = np.cumsum(B.d)
        tf, n = B.tf, B.n
        self.foot = Bm.footprint(H.h[:n * tf], H.l[:n * tf], 2 * H.tb[:n * tf] - H.v[:n * tf], H.v[:n * tf], tf, n, h, l, c)
        # box size for Renko and P&F: the average of ATR/close over the 100 bars before
        r = np.where(np.isfinite(self.at), self.at / c, 0.0)
        cs = np.concatenate([[0.0], np.cumsum(r)]); k = np.arange(self.n)
        lo = np.maximum(0, k - 100)
        cnt = np.minimum(k - 13, 100)
        self.box = np.where(cnt >= 20, (cs[k] - cs[lo]) / np.maximum(cnt, 1), np.nan)
        self.H = H

    def profile(self, size):
        """The prior sessions' value areas; `size` 0: day / week / month by timeframe, 1: week / month /
        quarter."""
        B = self.B
        if size == 0:
            return B.ses, B.prof
        tf, n = B.tf, B.n
        s = (B.day + 2) // 7 if tf == 1 else (B.month if tf == 4 else B.month // 3)
        s = (s - s[0]).astype(np.int64)
        hs = np.repeat(s, tf)
        return s, profile_sessions(self.H.h[:n * tf], self.H.l[:n * tf], self.H.v[:n * tf], hs, int(s[-1]) + 1, 60, 0.70)


def _alloc(K, n):
    S = np.zeros((2, K, n), np.int8)
    return S, np.full((2, K, n), np.nan), np.full((2, K, n), np.nan), np.zeros((2, K, n)), np.zeros((2, K, n), np.int64)


def _lists(S, ST, TG, SL, MB, log=False):
    out = []
    for k in range(S.shape[1]):
        a, b = S[0, k], S[1, k]
        idx = np.flatnonzero(a != b)
        d = (a[idx].astype(np.int64) - b[idx])
        up = d > 0
        if log:
            st = np.where(up, np.exp(ST[0, k, idx]), np.exp(-ST[1, k, idx]))
            tg = np.where(up, np.exp(TG[0, k, idx]), np.exp(-TG[1, k, idx]))
        else:
            st = np.where(up, ST[0, k, idx], -ST[1, k, idx])
            tg = np.where(up, TG[0, k, idx], -TG[1, k, idx])
        sl = np.where(up, SL[0, k, idx], -SL[1, k, idx])
        mb = np.where(up, MB[0, k, idx], MB[1, k, idx])
        out.append([idx, d, st, tg, sl, mb])
    return out


def signals(X, size, only=None):
    """[(method, setup, (idx, dir, stop, target, slope, max bars), exit state)] and the method states."""
    B = X.B; n = X.n; Lo, Sh, at = X.long, X.short, X.at
    out = []; st = {}
    want = lambda m: only is None or m in only
    zero = np.zeros(n)

    def add(m, lists, xs):
        for k, name in enumerate(METHODS[m]):
            x = xs[k] if isinstance(xs, (list, tuple)) else xs
            if x is None:
                x = last_dir(n, lists[k][0], lists[k][1])
            out.append((m, name, lists[k], x))

    s = SWING[size]
    if want('SMC/ICT'):
        S, ST, TG, SL, MB = _alloc(len(A.SMC), n); tr = np.zeros(n); t2 = np.zeros(n)
        A.smc(*Lo, at, s, B.pdh, B.pdl, B.pkey, B.hod, B.tf, S[0], ST[0], TG[0], MB[0], tr)
        A.smc(*Sh, at, s, -B.pdl, -B.pdh, B.pkey, B.hod, B.tf, S[1], ST[1], TG[1], MB[1], t2)
        add('SMC/ICT', _lists(S, ST, TG, SL, MB), tr)
        st['smc_trend'] = tr
        L = _lists(S, ST, TG, SL, MB)
        for k, nm in ((2, 'smc_ob'), (3, 'smc_fvg'), (4, 'smc_sweep'), (6, 'smc_pdl')):
            st[nm] = last_dir(n, L[k][0], L[k][1])
    if want('Market profile') and size < 2:
        ses, pr = X.profile(size)
        P, VH, VL, HI, LO = (pr[:, k].copy() for k in range(5))
        S, ST, TG, SL, MB = _alloc(len(A.AMT), n)
        A.amt(*Lo, at, ses, P, VH, VL, HI, LO, S[0], ST[0], TG[0])
        A.amt(*Sh, at, ses, -P, -VL, -VH, -LO, -HI, S[1], ST[1], TG[1])
        g = np.maximum(ses - 1, 0); ok = (ses > 0) & np.isfinite(P[g])
        pos = np.where(ok, np.sign(B.c - P[g]), 0.0)
        add('Market profile', _lists(S, ST, TG, SL, MB), pos)
        w = np.where(ok, np.maximum(VH[g] - VL[g], 1e-12), 1.0)
        st['amt_poc'] = np.clip(np.where(ok, (B.c - P[g]) / w, 0.0), -2, 2)
        st['amt_value'] = np.where(ok, (B.c > VH[g]) * 1.0 - (B.c < VL[g]) * 1.0, 0.0)
        g2 = np.maximum(ses - 2, 0); ok2 = (ses > 1) & ok & np.isfinite(P[g2])
        st['amt_migration'] = np.where(ok2, ((VH[g] > VH[g2]) & (VL[g] > VL[g2])) * 1.0 - ((VH[g] < VH[g2]) & (VL[g] < VL[g2])) * 1.0, 0.0)
    if want('Dow'):
        S, ST, TG, SL, MB = _alloc(len(A.DOW), n); tr = np.zeros(n); t2 = np.zeros(n)
        mk = X.market[size] if X.market is not None else zero
        A.dow(*Lo, B.v, at, s, X.vavg, X.hh20, X.ll20, mk, S[0], ST[0], TG[0], tr)
        A.dow(*Sh, B.v, at, s, X.vavg, -X.ll20, -X.hh20, -mk, S[1], ST[1], TG[1], t2)
        add('Dow', _lists(S, ST, TG, SL, MB), tr)
        st['dow_trend'] = tr; st['dow_market'] = mk.copy()
    if want('Harmonics'):
        S, ST, TG, SL, MB = _alloc(len(A.HARM), n)
        A.harm(*Lo, at, HARM_S[size], 0.06, A._G, S[0], ST[0], TG[0])
        A.harm(*Sh, at, HARM_S[size], 0.06, A._G, S[1], ST[1], TG[1])
        L = _lists(S, ST, TG, SL, MB)
        add('Harmonics', L, None)
        st['harmonic'] = recent(n, L, 20)
    if want('Gann'):
        S, ST, TG, SL, MB = _alloc(len(A.GANN), n)
        t1, tp, bt = A.swing_chart(Lo[1], Lo[2], Lo[3], 2 + size)
        t2, tp2, bt2 = A.swing_chart(Sh[1], Sh[2], Sh[3], 2 + size)
        hl = A.hilo(Lo[1], Lo[2], Lo[3], HILO[size])
        A.gann(*Lo, at, s, t1, bt, hl, 1, S[0], ST[0], TG[0])
        A.gann(*Sh, at, s, t2, bt2, -hl, -1, S[1], ST[1], TG[1])
        add('Gann', _lists(S, ST, TG, SL, MB), [t1, hl, t1, t1, t1, t1])
        st['gann_swing'] = t1; st['gann_hilo'] = hl
    if want('VSA'):
        S, ST, TG, SL, MB = _alloc(len(A.VSA), n)
        A.vsa(*Lo, B.v, at, VSA_RV[size], X.vavg, X.hh20, X.ll20, X.ma50, S[0], ST[0], TG[0])
        A.vsa(*Sh, B.v, at, VSA_RV[size], X.vavg, -X.ll20, -X.hh20, -X.ma50, S[1], ST[1], TG[1])
        rg = B.h - B.l
        clv = np.where(rg > 0, (2 * B.c - B.h - B.l) / np.where(rg > 0, rg, 1), 0.0)
        rv = np.where(X.vavg > 0, np.minimum(B.v / np.where(X.vavg > 0, X.vavg, 1), 5.0), 0.0); rv[~np.isfinite(rv)] = 0.0
        m = (10, 20, 50)[size]
        num, den = ema(clv * rv, m), ema(rv, m)
        pr = np.where(den > 0, num / np.where(den > 0, den, 1), 0.0); pr[~np.isfinite(pr)] = 0.0
        L = _lists(S, ST, TG, SL, MB)
        add('VSA', L, np.sign(pr))
        st['vsa_pressure'] = pr * 3; st['vsa_signal'] = recent(n, L, 20)
    if want('Ichimoku'):
        a_, b_, c_ = ICHI_LEN[size]
        mid = lambda k: (rmax(B.h, k) + rmin(B.l, k)) / 2
        ten, kij, spb = mid(a_), mid(b_), mid(c_); spa = (ten + kij) / 2
        hh, ll = rmax(B.h, b_), rmin(B.l, b_)
        tk, cl, kj, sc = Bm.ichi_states(B.c, ten, kij, spa, spb, b_)
        S, ST, TG, SL, MB = _alloc(len(Bm.ICHI), n)
        Bm.ichi(*Lo, at, ten, kij, spa, spb, b_, hh, S[0], ST[0], TG[0])
        Bm.ichi(*Sh, at, -ten, -kij, -spa, -spb, b_, -ll, S[1], ST[1], TG[1])
        add('Ichimoku', _lists(S, ST, TG, SL, MB), [tk, cl, kj, kj, kj])
        st['ichi_score'] = sc; st['ichi_cloud'] = cl
    if want('Point & figure'):
        S, ST, TG, SL, MB = _alloc(len(Bm.PNF), n); s1 = np.zeros(n); s2 = np.zeros(n)
        x = np.log(B.c)
        Bm.pnf(x, X.box * BOX[size], S[0], ST[0], TG[0], s1)
        Bm.pnf(-x, X.box * BOX[size], S[1], ST[1], TG[1], s2)
        add('Point & figure', _lists(S, ST, TG, SL, MB, True), s1)
        st['pnf_signal'] = s1
    if want('Pitchfork'):
        S, ST, TG, SL, MB = _alloc(len(Bm.FORK), n); sl = np.zeros(n); pl = np.zeros(n); q1 = np.zeros(n); q2 = np.zeros(n)
        Bm.fork(*Lo, at, FORK_S[size], S[0], ST[0], TG[0], SL[0], sl, pl)
        Bm.fork(*Sh, at, FORK_S[size], S[1], ST[1], TG[1], SL[1], q1, q2)
        add('Pitchfork', _lists(S, ST, TG, SL, MB), None)
        st['fork_slope'] = sl; st['fork_place'] = pl
    if want('Wolfe'):
        S, ST, TG, SL, MB = _alloc(len(Bm.WOLFE), n)
        Bm.wolfe(*Lo, at, HARM_S[size], S[0], ST[0], TG[0], SL[0])
        Bm.wolfe(*Sh, at, HARM_S[size], S[1], ST[1], TG[1], SL[1])
        L = _lists(S, ST, TG, SL, MB)
        add('Wolfe', L, None)
        st['wolfe'] = recent(n, L, 20)
    if want('Renko'):
        S, ST, TG, SL, MB = _alloc(len(Bm.RENKO), n)
        d1 = np.zeros(n); t1 = np.zeros(n); d2 = np.zeros(n); t2 = np.zeros(n); x = np.log(B.c)
        Bm.renko(x, X.box * BOX[size], S[0], ST[0], TG[0], d1, t1)
        Bm.renko(-x, X.box * BOX[size], S[1], ST[1], TG[1], d2, t2)
        L = _lists(S, ST, TG, SL, MB, True)
        S, ST, TG, SL, MB = _alloc(len(Bm.RENKO), n)
        Bm.range_bars(*Lo, at, BOX[size] * 2, S[0], ST[0], TG[0])
        Bm.range_bars(*Sh, at, BOX[size] * 2, S[1], ST[1], TG[1])
        L[4] = _lists(S, ST, TG, SL, MB)[4]
        add('Renko', L, [d1, d1, t1, t1, None])
        st['renko_dir'] = d1; st['renko_trend'] = t1
        st['range_structure'] = last_dir(n, L[4][0], L[4][1])
    if want('Order flow'):
        S, ST, TG, SL, MB = _alloc(len(Bm.FLOW), n)
        fe = ema(X.dr, FLOW_N[size]); fe[~np.isfinite(fe)] = 0.0
        zt = FLOW_Z[size]
        Bm.flow(*Lo, at, X.dr, X.z, X.tz, X.cvd, fe, X.foot, X.hh20, X.ll20, s, zt, S[0], ST[0], TG[0])
        Bm.flow(*Sh, at, -X.dr, -X.z, X.tz, -X.cvd, -fe, -X.foot, -X.ll20, -X.hh20, s, zt, S[1], ST[1], TG[1])
        L = _lists(S, ST, TG, SL, MB)
        add('Order flow', L, np.sign(fe))
        st['flow_trend'] = np.clip(fe * 10, -2, 2)
        st['flow_div'] = recent(n, [L[1]], 30); st['flow_absorb'] = recent(n, [L[0], L[7]], 20)
    return out, st


def recent(n, lists, span):
    """+1 / -1 fading to 0 over `span` bars after the latest signal of any of the lists."""
    ev = np.zeros(n)
    for L in lists:
        ev[L[0]] += L[1]
    ev = np.sign(ev)
    i = np.arange(n); last = np.maximum.accumulate(np.where(ev != 0, i, -10 ** 9))
    age = i - last
    return np.where(age < span, ev[np.maximum(last, 0)] * (1 - age / span), 0.0)


def dow_market(panel, fund, tf):
    """+1 when BTC and ETH both trend up by Dow's rule, -1 both down, else 0: [size, bar since 2020]."""
    import bars
    P = bars.open_panel(panel); N = 60624 // tf + 1; r = np.zeros((3, 2, N))
    for k, sym in enumerate(('BTCUSDT', 'ETHUSDT')):
        H = bars.Hours(panel, fund, P['syms'].index(sym)); B = bars.Bars(H, tf); X = Ctx(B, H, None)
        for z in range(3):
            r[z, k, B.hour // tf] = signals(X, z, only=('Dow',))[1]['dow_trend']
    return np.where((r[:, 0] > 0) & (r[:, 1] > 0), 1.0, np.where((r[:, 0] < 0) & (r[:, 1] < 0), -1.0, 0.0))
